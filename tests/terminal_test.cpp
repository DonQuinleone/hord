#include <memory>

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

constexpr std::string_view kTwoLines = "\x1b[35muser \x1b[34m~\r\n\x1b[0m$ ";

// The same prompt from a shell that marks it.
std::string marked(std::string_view prompt) { return "\x1b]133;A\x07" + std::string(prompt) + "\x1b]133;B\x07"; }

void run(Terminal& terminal, std::string_view keys, std::string_view output, std::string_view prompt, int status = 0) {
  type(terminal, keys);
  terminal.noteInput("\r");
  feed(terminal, "\r\n\x1b]133;C\x07");
  feed(terminal, output);
  feed(terminal, "\x1b]133;D;" + std::to_string(status) + "\x07");
  feed(terminal, prompt);
}

void shellMarksAreExact() {
  Terminal terminal(80, 24);
  const auto prompt = marked(kTwoLines);
  feed(terminal, "Last login: today\r\n" + prompt);
  run(terminal, "ls", "a\r\nb\r\n", prompt);
  run(terminal, "cd /etc", "", prompt);
  // No new line at the end, and a last line that ends like the prompt.
  run(terminal, "printf x", "one\r\ncost in $", prompt, 3);
  const auto commands = terminal.commands();
  EXPECT_EQ(commands.size(), 3u);
  EXPECT_EQ(terminal.output(0), "a\nb");
  EXPECT_EQ(terminal.output(0, true), "user ~\n$ ls\na\nb");
  EXPECT_EQ(terminal.output(1), "");
  EXPECT_EQ(terminal.output(1, true), "user ~\n$ cd /etc");
  EXPECT_EQ(terminal.output(2), "one\ncost in $");
  EXPECT_EQ(commands[0].row, 1u);
  EXPECT_EQ(commands[0].endRow, commands[1].row);
  EXPECT_EQ(commands[0].status.value_or(-1), 0);
  EXPECT_EQ(commands[2].status.value_or(-1), 3);
  EXPECT_EQ(terminal.busy(), false);

  Terminal restored(terminal.snapshot(), terminal.savedMarks());
  run(restored, "id", "uid=0\r\n", prompt);
  EXPECT_EQ(restored.commands().size(), 4u);
  EXPECT_EQ(restored.output(2, true), "user ~\n$ printf x\none\ncost in $");
  EXPECT_EQ(restored.commands()[2].status.value_or(-1), 3);
  EXPECT_EQ(restored.output(3), "uid=0");
  for (const uint16_t columns : {6, 40}) {
    restored.resize(columns, 24, 8, 16);
    EXPECT_EQ(restored.output(2), "one\ncost in $");
  }
}

void shellMarksCoverRunningCommands() {
  Terminal terminal(80, 24);
  feed(terminal, marked("$ "));
  type(terminal, "make");
  terminal.noteInput("\r");
  feed(terminal, "\r\n\x1b]133;C\x07" "50% ");
  EXPECT_EQ(terminal.busy(), true);
  EXPECT_EQ(terminal.output(0), "50%");
  // The answer to a question is part of the output.
  feed(terminal, "\r\nContinue? [y/N] ");
  type(terminal, "y");
  terminal.noteInput("\r");
  feed(terminal, "\r\ndone\r\n\x1b]133;D;0\x07" + marked("$ "));
  EXPECT_EQ(terminal.commands().size(), 1u);
  EXPECT_EQ(terminal.output(0), "50%\nContinue? [y/N] y\ndone");
}

void shellMarksLeaveOutRightPromptsAndContinuations() {
  Terminal terminal(20, 24);
  feed(terminal, marked("$ "));
  feed(terminal, "\x1b" "7\x1b[16G\x1b]133;P;k=r\x07" "9:41\x1b" "8\x1b]133;B\x07");
  feed(terminal, "for i in 1\r\n\x1b]133;A;k=s\x07> \x1b]133;B\x07" "do ls; done");
  feed(terminal, "\r\n\x1b]133;C\x07" "x\r\n\x1b]133;D;0\x07" + marked("$ "));
  EXPECT_EQ(terminal.commands()[0].text, "for i in 1\ndo ls; done");
  EXPECT_EQ(terminal.output(0), "x");
}

void commandsInsideAnSshSessionAreFound() {
  Terminal terminal(80, 24);
  feed(terminal, marked("$ "));
  type(terminal, "ssh web1");
  terminal.noteInput("\r");
  feed(terminal, "\r\n\x1b]133;C\x07Welcome\r\nroot@web1:~# ");
  type(terminal, "uptime");
  EXPECT_EQ(terminal.busy(), true);
  enter(terminal, "up 3 days\r\n", "root@web1:~# ");
  EXPECT_EQ(terminal.busy(), false);
  EXPECT_EQ(terminal.output(1), "up 3 days");
  type(terminal, "exit");
  terminal.noteInput("\r");
  feed(terminal, "\r\nlogout\r\n\x1b]133;D;0\x07" + marked("$ "));
  run(terminal, "ls", "file\r\n", marked("$ "));
  EXPECT_EQ(terminal.commands().size(), 4u);
  EXPECT_EQ(terminal.output(0), "Welcome");
  EXPECT_EQ(terminal.output(2), "logout");
  EXPECT_EQ(terminal.output(3), "file");
}

void clearedCommandsAreForgotten() {
  Terminal terminal(80, 24);
  feed(terminal, marked("$ "));
  run(terminal, "ls", "a\r\nb\r\n", marked("$ "));
  run(terminal, "clear", "\x1b[H\x1b[2J\x1b[3J", marked("$ "));
  run(terminal, "id", "uid=0\r\n", marked("$ "));
  EXPECT_EQ(terminal.commands().size(), 1u);
  EXPECT_EQ(terminal.output(0, true), "$ id\nuid=0");
}

// Nothing marks the prompts here. What was typed before the screen was cleared
// must not come back when long output is written over it.
void clearingLeavesNoCommandsBehind() {
  Terminal terminal(40, 8);
  constexpr std::string_view prompt = "\x1b[31mroot web\x1b[0m\r\n# ";
  feed(terminal, prompt);
  for (int i = 0; i < 5; ++i) {
    type(terminal, "true");
    enter(terminal, "", prompt);
  }
  type(terminal, "clear");
  enter(terminal, "\x1b[H\x1b[2J", prompt);
  type(terminal, "list");
  std::string output, expected;
  for (int i = 0; i < 30; ++i) {
    output += "file " + std::to_string(i) + std::string(40, '.') + "\r\n";
    expected += "file " + std::to_string(i) + std::string(40, '.') + (i < 29 ? "\n" : "");
  }
  enter(terminal, output, prompt);
  const auto commands = terminal.commands();
  EXPECT_EQ(commands.back().text, "list");
  EXPECT_EQ(terminal.output(commands.size() - 1), expected);
}

// Development servers do this: they clear the screen and then write on it.
void clearingWhileRunningLeavesNothingBehind() {
  constexpr std::string_view prompt = "user@web:~$ ";
  Terminal typed(60, 10);
  feed(typed, prompt);
  for (int i = 0; i < 3; ++i) {
    type(typed, "true");
    enter(typed, "", prompt);
  }
  type(typed, "serve");
  enter(typed, "\x1b[2J\x1b[Hready on port 5173\r\n", "");
  EXPECT_EQ(typed.busy(), true);
  EXPECT_EQ(typed.commandCount(), size_t{0});
  feed(typed, prompt);
  EXPECT_EQ(typed.busy(), false);
  EXPECT_EQ(typed.commandCount(), size_t{0});
  type(typed, "ls");
  enter(typed, "a\r\n", prompt);
  EXPECT_EQ(typed.commandCount(), size_t{1});
  EXPECT_EQ(typed.output(0, true), "user@web:~$ ls\na");

  Terminal marked(60, 10);
  feed(marked, "\x1b]133;A\a$ \x1b]133;B\a");
  for (int i = 0; i < 3; ++i) run(marked, "true", "", "$ ");
  run(marked, "serve", "\x1b[2J\x1b[Hready on port 5173\r\n", "$ ");
  EXPECT_EQ(marked.commandCount(), size_t{0});
  const Terminal restored(marked.snapshot(), marked.savedMarks());
  EXPECT_EQ(restored.commandCount(), size_t{0});
  run(marked, "ls", "a\r\n", "$ ");
  EXPECT_EQ(marked.commandCount(), size_t{1});
  EXPECT_EQ(marked.output(0, true), "$ ls\na");
}

// Lines that leave the top of a scroll region are gone.
void scrollRegionsLeaveNothingBehind() {
  Terminal terminal(60, 10);
  feed(terminal, "title\r\n$ ");
  type(terminal, "one");
  enter(terminal, "1\r\n", "$ ");
  type(terminal, "two");
  enter(terminal, "2\r\n\x1b[2;8r\x1b[8;1Ha\r\nb\r\nc\r\nd\r\ne\r\nf\r\n\x1b[r\x1b[9;1H", "$ ");
  EXPECT_EQ(terminal.busy(), false);
  EXPECT_EQ(terminal.commandCount(), size_t{0});
}

void keepsCharactersWhole() {
  Terminal terminal(20, 5);
  // A person with a laptop, and a flag.
  feed(terminal, "\U0001F469\u200D\U0001F4BB\U0001F1EC\U0001F1E7");
  uint16_t column = 0;
  ghostty_terminal_get(terminal.handle(), GHOSTTY_TERMINAL_DATA_CURSOR_X, &column);
  EXPECT_EQ(column, uint16_t{4});
}

void findsPromptsOfTwoLines() {
  Terminal terminal(80, 40);
  feed(terminal, "Last login: today\r\n");
  feed(terminal, kTwoLines);
  type(terminal, "ls");
  enter(terminal, "a\r\nb\r\n", kTwoLines);
  EXPECT_EQ(terminal.output(0), "a\nb");
  EXPECT_EQ(terminal.output(0, true), "user ~\n$ ls\na\nb");
  type(terminal, "cd /etc");
  enter(terminal, "", "\x1b[35muser \x1b[34metc\r\n\x1b[0m$ ");
  EXPECT_EQ(terminal.output(0), "a\nb");
  EXPECT_EQ(terminal.output(1), "");
  EXPECT_EQ(terminal.output(1, true), "user ~\n$ cd /etc");
}

void keepsOutputThatOnlyLooksLikeAPrompt() {
  Terminal terminal(80, 40);
  feed(terminal, "$ ");
  for (int i = 0; i < 4; ++i) {
    type(terminal, "make");
    enter(terminal, "Building\r\n" + std::to_string(i) + " files\r\n", "$ ");
  }
  EXPECT_EQ(terminal.output(3), "Building\n3 files");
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

// What is saved when Hord quits, as a new shell finds it.
std::unique_ptr<Terminal> reopened(const Terminal& terminal) {
  auto again = std::make_unique<Terminal>(terminal.snapshot(), terminal.savedMarks());
  again->settle();
  return again;
}

std::string screen(const Terminal& terminal) {
  GhosttyFormatter formatter = nullptr;
  ghostty_formatter_terminal_new(nullptr, &formatter, terminal.handle());
  uint8_t* bytes = nullptr;
  size_t length = 0;
  ghostty_formatter_format_alloc(formatter, nullptr, &bytes, &length);
  std::string text(reinterpret_cast<const char*>(bytes), length);
  ghostty_free(nullptr, bytes, length);
  ghostty_formatter_free(formatter);
  return text;
}

void carriesOnBelowSavedOutput() {
  // The new prompt replaces the one that was waiting, both lines of it.
  const std::string_view prompt = "\x1b]133;A\x1b\\~/work\r\n$ \x1b]133;B\x1b\\";
  Terminal marked(80, 24);
  feed(marked, prompt);
  run(marked, "uptime", "up 3 days\r\n", prompt);
  auto again = reopened(marked);
  EXPECT_EQ(screen(*again), "~/work\n$ uptime\nup 3 days");
  feed(*again, prompt);
  EXPECT_EQ(screen(*again), "~/work\n$ uptime\nup 3 days\n~/work\n$");
  run(*again, "date", "today\r\n", prompt);
  EXPECT_EQ(again->commands().size(), 2u);
  EXPECT_EQ(again->output(0), "up 3 days");
  EXPECT_EQ(again->output(1), "today");

  // A line that was typed but not entered stays.
  feed(marked, "half");
  EXPECT_EQ(screen(*reopened(marked)), "~/work\n$ uptime\nup 3 days\n~/work\n$ half");

  Terminal plain(80, 24);
  session(plain);
  again = reopened(plain);
  EXPECT_EQ(screen(*again), "root@web:~# uptime\nup 3 days\nroot@web:~# journalctl -n 3\none\ntwo\n\nthree\nroot@web:~# true");
  feed(*again, "root@web:~# ");
  EXPECT_EQ(again->output(1), "one\ntwo\n\nthree");

  // A full-screen program was open, with the mouse and pasting changed.
  Terminal busy(80, 24);
  feed(busy, prompt);
  type(busy, "vim");
  feed(busy, "\x1b]133;C\x1b\\\r\n\x1b[?1049h\x1b[?1000h\x1b[?2004h\x1b[?25l\x1b[5;10r\x1b[31mfull screen");
  again = reopened(busy);
  feed(*again, "new");
  EXPECT_EQ(screen(*again), "~/work\n$ vim\nnew");
  EXPECT_EQ(again->busy(), false);
  bool mouse = true;
  ghostty_terminal_get(again->handle(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &mouse);
  EXPECT_EQ(mouse, false);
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

std::string order(const Terminal& terminal) {
  std::string result;
  for (const auto& rows : terminal.newestFirst()) result += std::to_string(rows.from) + "-" + std::to_string(rows.to) + " ";
  return result;
}

void ordersTheNewestFirst() {
  Terminal terminal(80, 12);
  feed(terminal, "Welcome\r\n");
  EXPECT_EQ(order(terminal), "0-2 ");
  session(terminal);
  EXPECT_EQ(order(terminal), "9-10 8-9 3-8 1-3 0-1 ");
  // A command that is still running has no prompt above it.
  type(terminal, "make");
  terminal.noteInput("\r");
  feed(terminal, "\r\ncompiling\r\n");
  EXPECT_EQ(order(terminal), "9-12 8-9 3-8 1-3 0-1 ");
  feed(terminal, "done\r\nroot@web:~# ");
  EXPECT_EQ(order(terminal), "12-13 9-12 8-9 3-8 1-3 0-1 ");
}

void ordersAClearedScreen() {
  Terminal terminal(80, 6);
  const auto prompt = marked("$ ");
  feed(terminal, prompt);
  run(terminal, "true", "", prompt);
  run(terminal, "seq 8", "1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n7\r\n8\r\n", prompt);
  EXPECT_EQ(order(terminal), "10-11 1-10 0-1 ");
  // What Ctrl+L cleared is below the blank rows.
  feed(terminal, "\x1b[H\x1b[2J" + prompt);
  auto rows = terminal.newestFirst();
  EXPECT_EQ(rows[0].to - rows[0].from, 1u);
  EXPECT_EQ(rows[1].to - rows[1].from, 5u);
  EXPECT_EQ(rows[1].from, rows[0].to);
  run(terminal, "id", "uid=0\r\n", prompt);
  rows = terminal.newestFirst();
  EXPECT_EQ(rows[1].to - rows[1].from, 2u);
  EXPECT_EQ(rows[2].to - rows[2].from, 3u);
  EXPECT_EQ(rows[1].from, rows[2].from - 3);
}

void findsLinks() {
  Terminal terminal(40, 12);
  const auto list = [&] {
    size_t rows = 0;
    ghostty_terminal_get(terminal.handle(), GHOSTTY_TERMINAL_DATA_TOTAL_ROWS, &rows);
    std::string result;
    for (const auto& link : terminal.links(0, uint32_t(rows))) {
      result += link.address + (link.named ? "*" : "");
      for (const auto& part : link.parts) result += " " + std::to_string(part.row) + ":" + std::to_string(part.first) + "-" + std::to_string(part.last);
      result += "\n";
    }
    return result;
  };
  const auto shows = [&](std::string_view output) {
    feed(terminal, "\x1b[H\x1b[2J\x1b[3J");
    feed(terminal, output);
    return list();
  };
  EXPECT_EQ(shows("See https://example.com/a_(b), or (http://x.example)."), "https://example.com/a_(b) 0:4-28\nhttp://x.example 0:35-39 1:0-10\n");
  EXPECT_EQ(shows("xhttps://no.example https:// file:///etc/hosts"), "");
  EXPECT_EQ(shows("\x1b]8;;https://example.com/1\x1b\\one\x1b]8;;\x1b\\ \x1b]8;;file:///bin/sh\x1b\\two\x1b]8;;\x1b\\"), "https://example.com/1* 0:0-2\n");
  EXPECT_EQ(shows("\x1b]8;;http://a.example\x1b\\http://a.example\x1b]8;;\x1b\\"), "http://a.example 0:0-15\n");
  // Wrapped by the terminal.
  EXPECT_EQ(shows("at https://example.com/a/long/path/that/goes/on done"), "https://example.com/a/long/path/that/goes/on 0:3-39 1:0-6\n");
  EXPECT_EQ(terminal.linkAt({2, 1})->address, "https://example.com/a/long/path/that/goes/on");
  EXPECT_EQ(terminal.linkAt({8, 1}).has_value(), false);
  // Broken by a program with margins, over three rows.
  EXPECT_EQ(shows("* https://example.com/a/long/path/that/\r\n  goes/on/for/quite/a/while/and/then/so\r\n  me/more for you"),
            "https://example.com/a/long/path/that/goes/on/for/quite/a/while/and/then/some/more 0:2-38 1:2-38 2:2-8\n");
  // Broken in a pane between others.
  EXPECT_EQ(shows("left     \xe2\x94\x82https://example.com/a/l\xe2\x94\x82right\r\nmore/text\xe2\x94\x82ong/path?q=1           \xe2\x94\x82side/2"),
            "https://example.com/a/long/path?q=1 0:10-32 1:10-21\n");
  EXPECT_EQ(shows("~ $      \xe2\x94\x82or https://example.com/a/pla\xe2\x94\x82\r\n         \xe2\x94\x82in, and more               \xe2\x94\x82"),
            "https://example.com/a/plain 0:13-37 1:10-11\n");
  // The next row is something else.
  EXPECT_EQ(shows("https://example.com/a/path/that/is/long2\r\nThen it said more"), "https://example.com/a/path/that/is/long2 0:0-39\n");
  EXPECT_EQ(shows("https://example.com/a\r\nb/c"), "https://example.com/a 0:0-20\n");
  EXPECT_EQ(shows("https://example.com/a/path/that/is/long2\r\nhttps://example.com/b"), "https://example.com/a/path/that/is/long2 0:0-39\nhttps://example.com/b 1:0-20\n");

  Terminal history(40, 4);
  for (int i = 0; i < 1000; ++i) feed(history, "https://example.com/" + std::to_string(i % 500) + "\r\nplain\r\n");
  const auto newest = history.addresses(3);
  EXPECT_EQ(newest.size(), 3u);
  EXPECT_EQ(newest[0], "https://example.com/499");
  EXPECT_EQ(newest[2], "https://example.com/497");
  EXPECT_EQ(history.addresses(9999).size(), 500u);
}

int main() {
  hord::installPngDecoder();
  imagesSurviveRestoring();
  showsPngImages();
  copiesEachCommand();
  shellMarksAreExact();
  shellMarksCoverRunningCommands();
  shellMarksLeaveOutRightPromptsAndContinuations();
  commandsInsideAnSshSessionAreFound();
  clearedCommandsAreForgotten();
  clearingLeavesNoCommandsBehind();
  clearingWhileRunningLeavesNothingBehind();
  scrollRegionsLeaveNothingBehind();
  keepsCharactersWhole();
  findsLinks();
  findsPromptsOfTwoLines();
  keepsOutputThatOnlyLooksLikeAPrompt();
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
  carriesOnBelowSavedOutput();
  ordersTheNewestFirst();
  ordersAClearedScreen();
}
