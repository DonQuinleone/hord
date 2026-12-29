#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif

#include "core/png.h"
#include "core/protocol.h"
#include "host/imagefiles.h"

using namespace hord;

namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kFirstWindowTimeout = std::chrono::seconds(30);
constexpr size_t kMaxOutputFrame = 1024 * 1024;
constexpr size_t kMaxBacklog = 4 * 1024 * 1024;
// Remote hosts rarely know a new terminal's name, so use one they all have.
constexpr const char* kTerminfo = "xterm-256color";

struct Host {
  std::unique_ptr<Terminal> terminal;
  std::string path;
  int pty = -1;
  int listener = -1;
  int client = -1;
  pid_t child = -1;
  bool keep = false;
  bool ending = false;
  bool attached = false;
  bool dark = true;
  bool remote = false;
  Size size;
  std::string toClient;
  std::string toPty;
  FrameReader reader;
  ImageFiles images;

};

Host* hostOf(void* terminal) { return static_cast<Host*>(static_cast<Terminal*>(terminal)->owner); }

void nonBlocking(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
}

int listenOn(const std::string& path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.size() >= sizeof address.sun_path) return -1;
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  const mode_t old = umask(0177);
  const bool ok = bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0 && listen(fd, 1) == 0;
  umask(old);
  if (!ok) {
    close(fd);
    return -1;
  }
  nonBlocking(fd);
  return fd;
}

// Moves what it can and keeps the rest. Returns false once the other end has gone.
bool drain(int fd, std::string& bytes) {
  size_t sent = 0;
  bool open = true;
  while (sent < bytes.size()) {
    const ssize_t n = write(fd, bytes.data() + sent, bytes.size() - sent);
    if (n > 0) {
      sent += static_cast<size_t>(n);
    } else if (n == 0 || errno != EINTR) {
      open = n < 0 && errno == EAGAIN;
      break;
    }
  }
  bytes.erase(0, sent);
  return open;
}

// The terminal as it was saved, ready for a new program, or an empty one.
std::unique_ptr<Terminal> restore(const std::string& history, const Size& size) {
  std::ifstream file(history, std::ios::binary);
  const std::string saved(std::istreambuf_iterator<char>(file), {});
  try {
    if (auto terminal = decodeState(saved)) {
      terminal->settle();
      terminal->resize(size.columns, size.rows, size.cellWidth, size.cellHeight);
      return terminal;
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "hord-host: %s\n", error.what());
  }
  return std::make_unique<Terminal>(size.columns, size.rows);
}

void dropClient(Host& host) {
  if (host.client < 0) return;
  close(host.client);
  host.client = -1;
  host.toClient.clear();
  host.reader = {};
  if (!host.keep) host.ending = true;
}

void handle(Host& host, Frame type, std::string_view body) {
  switch (type) {
    case Frame::Input:
      host.terminal->noteInput(body);
      host.toPty.append(body);
      appendFrame(host.toClient, Frame::Input, body);
      break;
    case Frame::Report:
      host.toPty.append(body);
      break;
    case Frame::Resize: {
      Size size;
      if (!decodeSize(body, size)) break;
      host.terminal->resize(size.columns, size.rows, size.cellWidth, size.cellHeight);
      winsize window{size.rows, size.columns, static_cast<unsigned short>(size.columns * size.cellWidth),
                     static_cast<unsigned short>(size.rows * size.cellHeight)};
      ioctl(host.pty, TIOCSWINSZ, &window);
      host.size = size;
      appendFrame(host.toClient, Frame::Resize, body);
      break;
    }
    case Frame::Colours: {
      Colours colours;
      if (!decodeColours(body, colours)) break;
      host.dark = colours.dark;
      host.terminal->setColours(colours);
      break;
    }
    case Frame::Keep:
      host.keep = !body.empty() && body.front() != 0;
      break;
    case Frame::End:
      host.ending = true;
      break;
    default:
      break;
  }
}

// A window can say End and hang up while it is being written to; what it
// said is still waiting to be read.
void hearTheRest(Host& host) {
  char buffer[65536];
  for (ssize_t n; (n = read(host.client, buffer, sizeof buffer)) > 0;) {
    host.reader.feed({buffer, static_cast<size_t>(n)}, [&](Frame type, std::string_view body) { handle(host, type, body); });
  }
}

void run(Host& host) {
  char buffer[65536];
  const auto deadline = Clock::now() + kFirstWindowTimeout;
  while (!host.ending) {
    pollfd fds[3] = {
        {host.listener, POLLIN, 0},
        {host.toClient.size() < kMaxBacklog ? host.pty : -1, POLLIN, 0},
        {host.client, POLLIN, 0},
    };
    if (!host.toPty.empty()) {
      fds[1].fd = host.pty;
      fds[1].events |= POLLOUT;
    }
    if (!host.toClient.empty()) fds[2].events |= POLLOUT;
    int timeout = -1;
    if (!host.attached) {
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
      if (left <= 0) {
        // The window that started this has gone without ever connecting.
        host.ending = true;
        break;
      }
      timeout = static_cast<int>(left);
    }
    const int ready = poll(fds, 3, timeout);
    if (ready < 0) {
      if (errno == EINTR) continue;
      host.ending = true;
      break;
    }

    if (fds[2].revents & (POLLIN | POLLHUP | POLLERR)) {
      const ssize_t n = read(host.client, buffer, sizeof buffer);
      const bool ok = n > 0 && host.reader.feed({buffer, static_cast<size_t>(n)}, [&](Frame type, std::string_view body) {
        handle(host, type, body);
      });
      if (!ok && !(n < 0 && (errno == EAGAIN || errno == EINTR))) dropClient(host);
    }

    if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
      const ssize_t n = read(host.pty, buffer, sizeof buffer);
      if (n > 0) {
        const std::string_view bytes(buffer, static_cast<size_t>(n));
        // A picture's name means nothing here when the program is on another host.
        const auto output = host.remote ? std::string(bytes) : host.images.feed(bytes);
        host.terminal->write({reinterpret_cast<const uint8_t*>(output.data()), output.size()});
        for (size_t at = 0; host.client >= 0 && at < output.size(); at += kMaxOutputFrame) {
          appendFrame(host.toClient, Frame::Output, std::string_view(output).substr(at, kMaxOutputFrame));
        }
      } else if (!(n < 0 && (errno == EAGAIN || errno == EINTR))) {
        break;
      }
    }
    if (!host.toPty.empty() && !drain(host.pty, host.toPty)) break;

    if (!host.ending && fds[0].revents & POLLIN) {
      const int next = accept(host.listener, nullptr, nullptr);
      if (next >= 0) {
        const bool keep = host.keep;
        host.keep = true;
        dropClient(host);
        host.keep = keep;
        nonBlocking(next);
        host.client = next;
        host.attached = true;
        appendFrame(host.toClient, Frame::Program, encodeNumber(static_cast<uint32_t>(host.child)));
        appendFrame(host.toClient, Frame::State, encodeState(*host.terminal));
      }
    }
    if (host.client >= 0 && !drain(host.client, host.toClient)) {
      hearTheRest(host);
      dropClient(host);
    }
  }

  // The program can take its time to end. Until then a new window must not find
  // this terminal, and afterwards the path may belong to its replacement.
  unlink(host.path.c_str());
  close(host.listener);
  if (host.ending) kill(-host.child, SIGHUP);
  close(host.pty);
  int status = 0;
  while (waitpid(host.child, &status, 0) < 0 && errno == EINTR) {
  }
  if (host.client >= 0) {
    const uint8_t code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    appendFrame(host.toClient, Frame::Exit, {reinterpret_cast<const char*>(&code), 1});
    fcntl(host.client, F_SETFL, 0);
    drain(host.client, host.toClient);
  }
}

}  // namespace

// hord-host [--remote] [--history FILE] SOCKET COLUMNS ROWS PROGRAM [ARGUMENT...]
int main(int argc, char** argv) {
  bool remote = false;
  std::string history;
  for (; argc > 1 && std::string_view(argv[1]).starts_with("--"); --argc, ++argv) {
    if (std::string_view(argv[1]) == "--remote") {
      remote = true;
    } else if (std::string_view(argv[1]) == "--history" && argc > 2) {
      history = argv[2];
      --argc;
      ++argv;
    }
  }
  if (argc < 5) {
    std::fprintf(stderr, "usage: hord-host [--remote] [--history file] socket columns rows program [argument...]\n");
    return 2;
  }
  const std::string path = argv[1];
  Size size;
  size.columns = static_cast<uint16_t>(std::atoi(argv[2]));
  size.rows = static_cast<uint16_t>(std::atoi(argv[3]));
  if (size.columns == 0 || size.rows == 0) return 2;

  installPngDecoder();
  Host host;
  host.size = size;
  host.terminal = restore(history, size);
  host.remote = remote;
  host.path = path;
  host.listener = listenOn(path);
  if (host.listener < 0) {
    std::perror("hord-host: cannot listen");
    return 1;
  }

  winsize window{size.rows, size.columns, 0, 0};
  host.child = forkpty(&host.pty, nullptr, nullptr, &window);
  if (host.child < 0) {
    std::perror("hord-host: cannot start a terminal");
    unlink(path.c_str());
    return 1;
  }
  if (host.child == 0) {
    setenv("TERM", kTerminfo, 1);
    setenv("COLORTERM", "truecolor", 1);
    setenv("TERM_PROGRAM", "hord", 1);
    setenv("TERM_PROGRAM_VERSION", HORD_VERSION, 1);
    execvp(argv[4], argv + 4);
    std::perror(argv[4]);
    _exit(127);
  }

  // Leave the window's session, so closing it cannot take this process with it.
  if (setsid() < 0 && errno != EPERM) std::perror("hord-host: setsid");
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGHUP, SIG_IGN);
  nonBlocking(host.pty);

  host.terminal->owner = &host;
  const GhosttyTerminalWritePtyFn reply = [](GhosttyTerminal, void* userdata, const uint8_t* data, size_t length) {
    hostOf(userdata)->toPty.append(reinterpret_cast<const char*>(data), length);
  };
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(reply));

  const GhosttyTerminalXtversionFn version = [](GhosttyTerminal, void*) {
    constexpr std::string_view name = "hord " HORD_VERSION;
    return GhosttyString{reinterpret_cast<const uint8_t*>(name.data()), name.size()};
  };
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_XTVERSION, reinterpret_cast<const void*>(version));
  const GhosttyString terminfo{reinterpret_cast<const uint8_t*>(kTerminfo), std::strlen(kTerminfo)};
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &terminfo);

  // The window does the copying.
  const GhosttyTerminalClipboardWriteFn copy = [](GhosttyTerminal, void* userdata, const GhosttyClipboardWrite* write) {
    GhosttyClipboardWriteReply reply{};
    reply.size = sizeof reply;
    reply.result = hostOf(userdata)->client >= 0 ? GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS : GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;
    write->reply(write, &reply);
  };
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, reinterpret_cast<const void*>(copy));
  // No program may read the clipboard. Without a reply from here it is told so,
  // but without this it would wait for ever.
  const GhosttyTerminalClipboardReadFn refuse = [](GhosttyTerminal, void*, const GhosttyClipboardRead*) {};
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_CLIPBOARD_READ, reinterpret_cast<const void*>(refuse));

  const GhosttyTerminalSizeFn sizeReport = [](GhosttyTerminal, void* userdata, GhosttySizeReportSize* out) {
    const Size& size = hostOf(userdata)->size;
    *out = {size.rows, size.columns, size.cellWidth, size.cellHeight};
    return true;
  };
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(sizeReport));
  const GhosttyTerminalColorSchemeFn scheme = [](GhosttyTerminal, void* userdata, GhosttyColorScheme* out) {
    *out = hostOf(userdata)->dark ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT;
    return true;
  };
  ghostty_terminal_set(host.terminal->handle(), GHOSTTY_TERMINAL_OPT_COLOR_SCHEME, reinterpret_cast<const void*>(scheme));

  run(host);
  return 0;
}
