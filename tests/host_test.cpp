#include <chrono>
#include <cstring>
#include <functional>
#include <thread>

#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "check.h"
#include "core/protocol.h"

using namespace hord;
using Clock = std::chrono::steady_clock;

namespace {

int dial(const std::string& path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::strcpy(address.sun_path, path.c_str());
  const auto deadline = Clock::now() + std::chrono::seconds(5);
  do {
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    const auto* to = reinterpret_cast<sockaddr*>(&address);
    if (connect(fd, to, sizeof address) == 0) return fd;
    close(fd);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  } while (Clock::now() < deadline);
  return -1;
}

class Window {
 public:
  explicit Window(const std::string& path) : fd_(dial(path)) {
    EXPECT_EQ(fd_ >= 0, true);
    EXPECT_EQ(waitFor([&] { return terminal != nullptr; }), true);
  }
  ~Window() { close(fd_); }

  void send(Frame type, std::string_view body) {
    std::string out;
    appendFrame(out, type, body);
    EXPECT_EQ(::write(fd_, out.data(), out.size()), static_cast<ssize_t>(out.size()));
  }

  void type(std::string_view keys) {
    send(Frame::Input, keys);
  }

  void run(std::string_view command) {
    const size_t before = terminal->commands().size();
    type(command);
    EXPECT_EQ(waitFor([&] { return cursorColumn() == 5 + command.size(); }), true);
    type("\r");
    EXPECT_EQ(waitFor([&] { return terminal->commands().size() == before + 1 && !terminal->busy() && cursorColumn() == 5; }), true);
  }

  uint16_t cursorColumn() const {
    uint16_t x = 0;
    ghostty_terminal_get(terminal->handle(), GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
    return x;
  }

  bool waitFor(const std::function<bool()>& done,
               Clock::duration patience = std::chrono::seconds(5)) {
    const auto deadline = Clock::now() + patience;
    while (!done()) {
      if (Clock::now() > deadline) return false;
      pollfd fd{fd_, POLLIN, 0};
      if (poll(&fd, 1, 50) <= 0) continue;
      char buffer[65536];
      const ssize_t n = read(fd_, buffer, sizeof buffer);
      if (n <= 0) {
        closed = true;
        return done();
      }
      reader_.feed({buffer, static_cast<size_t>(n)}, [&](Frame type, std::string_view body) {
        if (type == Frame::State) terminal = decodeState(body);
        if (type == Frame::Output) terminal->write({reinterpret_cast<const uint8_t*>(body.data()), body.size()});
        if (type == Frame::Input) terminal->noteInput(body);
        if (type == Frame::Exit) exitCode = static_cast<uint8_t>(body.front());
      });
    }
    return true;
  }

  std::unique_ptr<Terminal> terminal;
  int exitCode = -1;
  bool closed = false;

 private:
  int fd_ = -1;
  FrameReader reader_;
};

struct Session {
  Session(const char* host, const std::string& name, std::vector<const char*> program = {"sh"}) {
    const char* base = std::getenv("TMPDIR");
    std::string directory = std::string(base ? base : "/tmp") + "/bbXXXXXX";
    EXPECT_EQ(mkdtemp(directory.data()) != nullptr, true);
    path = directory + "/" + name;
    pid = fork();
    if (pid == 0) {
      setenv("PS1", "far> ", 1);
      setenv("PROMPT", "far> ", 1);
      std::vector<const char*> arguments = {host, path.c_str(), "80", "24"};
      arguments.insert(arguments.end(), program.begin(), program.end());
      arguments.push_back(nullptr);
      execv(host, const_cast<char**>(arguments.data()));
      _exit(127);
    }
  }
  bool gone() {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (Clock::now() < deadline) {
      if (waitpid(pid, nullptr, WNOHANG) == pid) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    kill(pid, SIGKILL);
    return false;
  }
  std::string path;
  pid_t pid;
};

void survivesTheWindow(const char* host) {
  Session session(host, "a");
  {
    Window window(session.path);
    EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 5; }), true);
    window.send(Frame::Keep, "\1");
    window.run("kept=yes; echo first");
    EXPECT_EQ(window.terminal->output(0), "first");
  }
  Window again(session.path);
  EXPECT_EQ(again.terminal->commands().size(), 1u);
  EXPECT_EQ(again.terminal->output(0), "first");
  again.run("echo $kept");
  EXPECT_EQ(again.terminal->output(1), "yes");
  again.type("exit 3\r");
  EXPECT_EQ(again.waitFor([&] { return again.exitCode >= 0; }), true);
  EXPECT_EQ(again.exitCode, 3);
  EXPECT_EQ(session.gone(), true);
  EXPECT_EQ(access(session.path.c_str(), F_OK), -1);
}

void endsWithTheWindow(const char* host) {
  Session session(host, "b");
  {
    Window window(session.path);
    window.waitFor([&] { return window.cursorColumn() == 5; });
  }
  EXPECT_EQ(session.gone(), true);
}

// Hord ends a terminal it will not bring back by saying so and
// hanging up, which can happen before the host has even taken the
// call.
void endsWhenToldBeforeAnswering(const char* host) {
  Session session(host, "e");
  {
    Window window(session.path);
    EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 5; }), true);
    window.send(Frame::Keep, "\1");
  }
  kill(session.pid, SIGSTOP);
  int status = 0;
  EXPECT_EQ(waitpid(session.pid, &status, WUNTRACED), session.pid);
  const int fd = dial(session.path);
  std::string end;
  appendFrame(end, Frame::End, {});
  const auto sent = ::write(fd, end.data(), end.size());
  EXPECT_EQ(sent, static_cast<ssize_t>(end.size()));
  close(fd);
  kill(session.pid, SIGCONT);
  EXPECT_EQ(session.gone(), true);
  EXPECT_EQ(access(session.path.c_str(), F_OK), -1);
}

// A busy terminal is being written to when its tab is closed, so the
// hang-up can come between the host's poll and its write.
void endsWhenToldWhileBusy(const char* host) {
  int lost = 0;
  for (int round = 0; round < 40; ++round) {
    Session session(host, "y", {"sh", "-c", "exec yes"});
    {
      Window window(session.path);
      window.send(Frame::Keep, "\1");
      const auto busy = std::chrono::milliseconds(100);
      window.waitFor([] { return false; }, busy);
      window.send(Frame::End, {});
    }
    const bool ended = session.gone();
    if (!ended || access(session.path.c_str(), F_OK) == 0) ++lost;
  }
  EXPECT_EQ(lost, 0);
}

void leavesRoomForItsReplacement(const char* host) {
  Session session(host, "c", {"sh", "-c", "trap '' HUP; echo ready; sleep 1"});
  {
    Window window(session.path);
    EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 0 && window.terminal->commands().empty(); }), true);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  EXPECT_EQ(access(session.path.c_str(), F_OK), -1);
  EXPECT_EQ(waitpid(session.pid, nullptr, WNOHANG), 0);
  EXPECT_EQ(session.gone(), true);
}

void carriesHeavyOutput(const char* host) {
  Session session(host, "c");
  Window window(session.path);
  EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 5; }), true);
  window.run("i=0; while [ $i -lt 20000 ]; do echo line-$i; i=$((i+1)); done");
  const auto output = window.terminal->output(0);
  EXPECT_EQ(output.substr(0, 14), "line-0\nline-1\n");
  EXPECT_EQ(output.substr(output.size() - 10), "line-19999");
}

// Real shells redraw the line as it is edited. Each runs inside another shell,
// which is all a remote session looks like from here.
void worksInShell(const char* host, const char* nested) {
  Session session(host, "s", {"sh", "-c", nested});
  Window window(session.path);
  EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 5; }), true);
  window.run("echo one; echo two");
  window.run("true");
  window.type("\x1b[A\x1b[A");
  EXPECT_EQ(window.waitFor([&] { return window.cursorColumn() == 23; }), true);
  window.type("\r");
  EXPECT_EQ(window.waitFor([&] { return window.terminal->commands().size() == 3 && window.cursorColumn() == 5; }), true);
  EXPECT_EQ(window.terminal->commands()[2].text, "echo one; echo two");
  EXPECT_EQ(window.terminal->output(0), "one\ntwo");
  EXPECT_EQ(window.terminal->output(1), "");
  EXPECT_EQ(window.terminal->output(2), "one\ntwo");
}

}  // namespace

int main(int, char** argv) {
  survivesTheWindow(argv[1]);
  leavesRoomForItsReplacement(argv[1]);
  endsWithTheWindow(argv[1]);
  endsWhenToldBeforeAnswering(argv[1]);
  endsWhenToldWhileBusy(argv[1]);
  carriesHeavyOutput(argv[1]);
  for (const auto& [shell, command] : std::vector<std::pair<std::string, const char*>>{
           {"bash", "export PS1='far> '; exec bash --norc --noprofile"},
           {"zsh", "exec zsh -f"},
           {"fish", "exec fish --no-config -C 'function fish_prompt; echo -n \"far> \"; end; function fish_greeting; end'"},
       }) {
    if (std::system(("command -v " + shell + " >/dev/null").c_str()) != 0) continue;
    std::cout << shell << std::endl;
    worksInShell(argv[1], command);
  }
}
