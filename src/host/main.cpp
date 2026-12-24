#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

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

using namespace hord;

namespace {

constexpr size_t kMaxBacklog = 4 * 1024 * 1024;

struct Host {
  Terminal terminal;
  int pty = -1;
  int listener = -1;
  int client = -1;
  pid_t child = -1;
  bool keep = false;
  bool ending = false;
  std::string toClient;
  std::string toPty;
  FrameReader reader;

  explicit Host(const Size& size) : terminal(size.columns, size.rows) {}
};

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
  while (!bytes.empty()) {
    const ssize_t n = write(fd, bytes.data(), bytes.size());
    if (n > 0) {
      bytes.erase(0, static_cast<size_t>(n));
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else {
      return n < 0 && errno == EAGAIN;
    }
  }
  return true;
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
      host.terminal.noteInput(body);
      host.toPty.append(body);
      break;
    case Frame::Report:
      host.toPty.append(body);
      break;
    case Frame::Resize: {
      Size size;
      if (!decodeSize(body, size)) break;
      host.terminal.resize(size.columns, size.rows, size.cellWidth, size.cellHeight);
      winsize window{size.rows, size.columns, static_cast<unsigned short>(size.columns * size.cellWidth),
                     static_cast<unsigned short>(size.rows * size.cellHeight)};
      ioctl(host.pty, TIOCSWINSZ, &window);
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

int run(Host& host) {
  char buffer[65536];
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
    if (poll(fds, 3, -1) < 0) {
      if (errno == EINTR) continue;
      return 1;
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
        host.terminal.write({reinterpret_cast<const uint8_t*>(buffer), static_cast<size_t>(n)});
        if (host.client >= 0) appendFrame(host.toClient, Frame::Output, {buffer, static_cast<size_t>(n)});
      } else if (!(n < 0 && (errno == EAGAIN || errno == EINTR))) {
        break;
      }
    }
    if (!host.toPty.empty() && !drain(host.pty, host.toPty)) break;

    if (fds[0].revents & POLLIN) {
      const int next = accept(host.listener, nullptr, nullptr);
      if (next >= 0) {
        const bool keep = host.keep;
        host.keep = true;
        dropClient(host);
        host.keep = keep;
        nonBlocking(next);
        host.client = next;
        appendFrame(host.toClient, Frame::State, encodeState(host.terminal));
      }
    }
    if (host.client >= 0 && !drain(host.client, host.toClient)) dropClient(host);
  }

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
  return 0;
}

}  // namespace

// hord-host SOCKET COLUMNS ROWS PROGRAM [ARGUMENT...]
int main(int argc, char** argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: hord-host socket columns rows program [argument...]\n");
    return 2;
  }
  const std::string path = argv[1];
  Size size;
  size.columns = static_cast<uint16_t>(std::atoi(argv[2]));
  size.rows = static_cast<uint16_t>(std::atoi(argv[3]));
  if (size.columns == 0 || size.rows == 0) return 2;

  installPngDecoder();
  Host host(size);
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
    // Remote hosts rarely know a new terminal's name, so use one they all have.
    setenv("TERM", "xterm-256color", 1);
    setenv("COLORTERM", "truecolor", 1);
    setenv("TERM_PROGRAM", "hord", 1);
    execvp(argv[4], argv + 4);
    std::perror(argv[4]);
    _exit(127);
  }

  // Leave the window's session, so closing it cannot take this process with it.
  if (setsid() < 0 && errno != EPERM) std::perror("hord-host: setsid");
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGHUP, SIG_IGN);
  nonBlocking(host.pty);

  ghostty_terminal_set(host.terminal.handle(), GHOSTTY_TERMINAL_OPT_USERDATA, &host);
  const GhosttyTerminalWritePtyFn reply = [](GhosttyTerminal, void* userdata, const uint8_t* data, size_t length) {
    static_cast<Host*>(userdata)->toPty.append(reinterpret_cast<const char*>(data), length);
  };
  ghostty_terminal_set(host.terminal.handle(), GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(reply));

  const int status = run(host);
  unlink(path.c_str());
  return status;
}
