#include "core/terminal.h"

#include "check.h"
#include "core/png.h"

using hord::Terminal;

namespace {

void feed(Terminal& terminal, std::string_view bytes) {
  terminal.write({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
}

// A remote shell with no integration: it echoes keys and prints a prompt.
void type(Terminal& terminal, std::string_view keys) {
  for (const char key : keys) {
    terminal.noteInput({&key, 1});
    feed(terminal, {&key, 1});
  }
}

void enter(Terminal& terminal, std::string_view output, std::string_view prompt = "root@web:~# ") {
  terminal.noteInput("\r");
  feed(terminal, "\r\n");
  feed(terminal, output);
  feed(terminal, prompt);
}

Terminal& session(Terminal& terminal) {
  feed(terminal, "root@web:~# ");
  type(terminal, "uptime");
  enter(terminal, "up 3 days\r\n");
  type(terminal, "journalctl -n 3");
  enter(terminal, "one\r\ntwo\r\n\r\nthree\r\n");
  type(terminal, "true");
  enter(terminal, "");
  return terminal;
}

void copiesEachCommand() {
  Terminal terminal(80, 24);
  session(terminal);
  const auto commands = terminal.commands();
  EXPECT_EQ(commands.size(), 3u);
  EXPECT_EQ(commands[0].text, "uptime");
  EXPECT_EQ(commands[1].text, "journalctl -n 3");
  EXPECT_EQ(commands[1].row, 2u);
  EXPECT_EQ(terminal.output(0), "up 3 days");
  EXPECT_EQ(terminal.output(1), "one\ntwo\n\nthree");
  EXPECT_EQ(terminal.output(1, true), "root@web:~# journalctl -n 3\none\ntwo\n\nthree");
  EXPECT_EQ(terminal.output(2), "");
}

void ignoresEmptyLines() {
  Terminal terminal(80, 24);
  session(terminal);
  enter(terminal, "");
  enter(terminal, "");
  EXPECT_EQ(terminal.commands().size(), 3u);
}

void survivesWrappingAndReflow() {
  Terminal terminal(20, 6);
  feed(terminal, "root@web:~# ");
  type(terminal, "echo a-long-argument-that-wraps");
  enter(terminal, "this output line is longer than twenty columns\r\n");
  type(terminal, "date");
  enter(terminal, "today\r\n");
  for (const uint16_t columns : {20, 60, 11, 80}) {
    terminal.resize(columns, 6, 8, 16);
    EXPECT_EQ(terminal.commands().size(), 2u);
    EXPECT_EQ(terminal.commands()[0].text, "echo a-long-argument-that-wraps");
    EXPECT_EQ(terminal.output(0), "this output line is longer than twenty columns");
    EXPECT_EQ(terminal.output(1), "today");
  }
}

void keepsMarksInScrollback() {
  Terminal terminal(80, 5);
  feed(terminal, "root@web:~# ");
  type(terminal, "seq 2000");
  std::string lines;
  for (int i = 1; i <= 2000; ++i) lines += std::to_string(i) + "\r\n";
  enter(terminal, lines);
  type(terminal, "id");
  enter(terminal, "uid=0(root)\r\n");
  const auto output = terminal.output(0);
  EXPECT_EQ(output.substr(0, 6), "1\n2\n3\n");
  EXPECT_EQ(output.substr(output.size() - 9), "1999\n2000");
  EXPECT_EQ(terminal.output(1), "uid=0(root)");
}

void passwordsDoNotSplitOutput() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  type(terminal, "sudo id");
  terminal.noteInput("\r");
  feed(terminal, "\r\nPassword: ");
  terminal.noteInput("hunter2");
  terminal.noteInput("\r");
  feed(terminal, "\r\nuid=0(root)\r\n$ ");
  EXPECT_EQ(terminal.commands().size(), 1u);
  EXPECT_EQ(terminal.output(0), "Password:\nuid=0(root)");
}

void ignoresFullScreenPrograms() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  type(terminal, "vim");
  terminal.noteInput("\r");
  feed(terminal, "\r\n\x1b[?1049h");
  type(terminal, "ihello");
  terminal.noteInput("\r");
  feed(terminal, "\x1b[?1049l$ ");
  type(terminal, "ls");
  enter(terminal, "file\r\n", "$ ");
  EXPECT_EQ(terminal.commands().size(), 2u);
  EXPECT_EQ(terminal.output(1), "file");
}

void slowEchoStillMarks() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  terminal.noteInput("hostname");
  terminal.noteInput("\r");
  feed(terminal, "hostname\r\nweb01\r\n$ ");
  EXPECT_EQ(terminal.commands()[0].text, "hostname");
  EXPECT_EQ(terminal.output(0), "web01");
}

void runningCommandKeepsItsLastLine() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  type(terminal, "curl x");
  terminal.noteInput("\r");
  feed(terminal, "\r\nstarting\r\n 42% done");
  EXPECT_EQ(terminal.output(0), "starting\n 42% done");
  EXPECT_EQ(terminal.busy(), true);
  feed(terminal, "\r100% done\r\n$ ");
  EXPECT_EQ(terminal.busy(), false);
}

void pastedNewlinesAreOneCommand() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  terminal.noteInput("\x1b[200~echo a\recho b\x1b[201~");
  feed(terminal, "echo a; echo b");
  terminal.noteInput("\r");
  feed(terminal, "\r\na\r\nb\r\n$ ");
  EXPECT_EQ(terminal.commands().size(), 1u);
  EXPECT_EQ(terminal.output(0), "a\nb");
}

void cancelledLinesAreForgotten() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  type(terminal, "rm -rf");
  terminal.noteInput("\x03");
  feed(terminal, "^C\r\n$ ");
  type(terminal, "ls");
  enter(terminal, "file\r\n", "$ ");
  EXPECT_EQ(terminal.commands().size(), 1u);
  EXPECT_EQ(terminal.commands()[0].text, "ls");
}

void singleKeyAnswersAreNotCommands() {
  Terminal terminal(80, 24);
  feed(terminal, "$ ");
  type(terminal, "upgrade");
  terminal.noteInput("\r");
  feed(terminal, "\r\nContinue? [y/N] ");
  type(terminal, "y");
  feed(terminal, "\r\ndone\r\n$ ");
  type(terminal, "ls");
  enter(terminal, "file\r\n", "$ ");
  EXPECT_EQ(terminal.commands().size(), 2u);
  EXPECT_EQ(terminal.commands()[1].text, "ls");
  EXPECT_EQ(terminal.output(0), "Continue? [y/N] y\ndone");
  EXPECT_EQ(terminal.output(1), "file");
}

void linesAddedWhileEditingAreOneCommand() {
  Terminal terminal(80, 24);
  session(terminal);
  type(terminal, "echo a >");
  terminal.noteInput("\n");
  feed(terminal, "\r\n");
  type(terminal, "file #");
  type(terminal, "x");
  enter(terminal, "");
  EXPECT_EQ(terminal.commands().back().row, 8u);
}

void survivesClearingWhileTyping() {
  Terminal terminal(80, 24);
  feed(terminal, "old\r\nolder\r\n$ ");
  type(terminal, "da");
  terminal.noteInput("\x0c");
  feed(terminal, "\x1b[H\x1b[2J$ da");
  type(terminal, "te");
  enter(terminal, "today\r\n", "$ ");
  EXPECT_EQ(terminal.commands()[0].text, "date");
  EXPECT_EQ(terminal.output(0), "today");
}

void restoresFromSnapshot() {
  Terminal terminal(80, 5);
  session(terminal);
  Terminal restored(terminal.snapshot(), terminal.savedMarks());
  EXPECT_EQ(restored.commands().size(), 3u);
  EXPECT_EQ(restored.output(1), "one\ntwo\n\nthree");
  type(restored, "id");
  enter(restored, "uid=0\r\n");
  EXPECT_EQ(restored.output(3), "uid=0");
}

int visibleImages(const Terminal& terminal) {
  GhosttyRenderState state = nullptr;
  GhosttyRenderStateImageIterator images = nullptr;
  ghostty_render_state_new(nullptr, &state);
  ghostty_render_state_image_iterator_new(nullptr, &images);
  ghostty_render_state_update(state, terminal.handle());
  ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &images);
  int count = 0;
  while (ghostty_render_state_image_iterator_next(images)) ++count;
  ghostty_render_state_image_iterator_free(images);
  ghostty_render_state_free(state);
  return count;
}

void imagesSurviveRestoring() {
  Terminal terminal(80, 24);
  terminal.resize(80, 24, 8, 16);
  feed(terminal, "\x1b_Ga=T,f=32,i=7,s=1,v=1,c=4,r=2;/wAA/w==\x1b\\");
  EXPECT_EQ(visibleImages(terminal), 1);
  Terminal restored(terminal.snapshot(), terminal.savedMarks());
  EXPECT_EQ(visibleImages(restored), 1);
}

void showsPngImages() {
  Terminal terminal(80, 24);
  terminal.resize(80, 24, 8, 16);
  feed(terminal, "\x1b_Ga=T,f=100,i=8,c=2,r=1;iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAEUlEQQ==\x1b\\");
  EXPECT_EQ(visibleImages(terminal), 0);
  feed(terminal, "\x1b_Ga=T,f=100,i=9,c=2,r=1;iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAEUlEQVR4nGP4z8AARAxg8j8AG/ID/fPnS7EAAAAASUVORK5CYII=\x1b\\");
  EXPECT_EQ(visibleImages(terminal), 1);
}

}  // namespace

int main() {
  hord::installPngDecoder();
  imagesSurviveRestoring();
  showsPngImages();
  copiesEachCommand();
  ignoresEmptyLines();
  survivesWrappingAndReflow();
  keepsMarksInScrollback();
  passwordsDoNotSplitOutput();
  ignoresFullScreenPrograms();
  slowEchoStillMarks();
  runningCommandKeepsItsLastLine();
  pastedNewlinesAreOneCommand();
  cancelledLinesAreForgotten();
  singleKeyAnswersAreNotCommands();
  linesAddedWhileEditingAreOneCommand();
  survivesClearingWhileTyping();
  restoresFromSnapshot();
}
