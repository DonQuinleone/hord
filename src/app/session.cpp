#include "app/session.h"

#include "app/shell.h"

#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#endif

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <utility>

#include "app/settings.h"

using namespace hord;

namespace {

constexpr int kConnectAttempts = 100;
constexpr int kConnectInterval = 20;
constexpr int kEndWait = 2000;
constexpr qint64 kWorthMentioning = 5000;
constexpr int kLookEvery = 100;

QString folderOf(uint32_t process) {
#ifdef __APPLE__
  proc_vnodepathinfo info{};
  if (proc_pidinfo(static_cast<int>(process), PROC_PIDVNODEPATHINFO, 0, &info, sizeof info) != sizeof info) return {};
  return QFile::decodeName(info.pvi_cdir.vip_path);
#else
  return QFile::symLinkTarget("/proc/" + QString::number(process) + "/cwd");
#endif
}

Session* sessionOf(void* terminal) { return static_cast<Session*>(static_cast<Terminal*>(terminal)->owner); }

}  // namespace

QString Session::runDirectory() {
  if (qEnvironmentVariableIsSet("HORD_HOME")) return Settings::directory() + "/run";
#ifdef Q_OS_MACOS
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/hord/run";
#else
  return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/hord";
#endif
}

QString Session::scriptDirectory() {
  if (qEnvironmentVariableIsSet("HORD_HOME")) return Settings::directory() + "/shell";
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/hord/shell";
}

QString Session::historyDirectory() {
  if (qEnvironmentVariableIsSet("HORD_HOME")) return Settings::directory() + "/history";
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/hord/history";
}

Session::Session(Spec spec, Settings* settings, QObject* parent)
    : QObject(parent), spec_(std::move(spec)), settings_(settings) {
  retry_.setSingleShot(true);
  connect(&retry_, &QTimer::timeout, this, &Session::attach);
  look_.setSingleShot(true);
  look_.setInterval(kLookEvery);
  connect(&look_, &QTimer::timeout, this, &Session::lookAtProgress);
  connect(&socket_, &QLocalSocket::connected, this, &Session::connected);
  connect(&socket_, &QLocalSocket::readyRead, this, &Session::receive);
  // Being turned away before seeing the terminal is an error, handled below.
  connect(&socket_, &QLocalSocket::disconnected, this, [this] {
    if (terminal_) finish();
  });
  connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
    if (terminal_ || closing_) return;
    if (!launched_) {
      if (mayLaunch_) return launch();
      started_ = false;
      return;
    }
    if (++attempts_ > kConnectAttempts) return finish();
    retry_.start(kConnectInterval);
  });
  connect(settings_, &Settings::changed, this, [this] {
    if (socket_.state() == QLocalSocket::ConnectedState) sendSettings();
  });
}

Session::~Session() {
  socket_.disconnect(this);
}

QString Session::socketPath() const { return runDirectory() + "/" + spec_.id; }

void Session::start() {
  mayLaunch_ = true;
  if (!started_ || ended_) begin();
}

bool Session::reconnect() {
  mayLaunch_ = false;
  begin();
  return started_ && !ended_;
}

void Session::saveHistory() const {
  if (!terminal_) return;
  QDir().mkpath(historyDirectory());
  QFile::setPermissions(historyDirectory(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  QSaveFile file(historyPath());
  if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) return;
  const auto state = encodeState(*terminal_);
  file.write(state.data(), static_cast<qint64>(state.size()));
  file.commit();
}

QString Session::folder() const {
  const auto now = spec_.kind == "ssh" || ended_ || !program_ ? QString() : folderOf(program_);
  return now.isEmpty() ? spec_.folder : now;
}

void Session::begin() {
  started_ = true;
  const QByteArray directory = QFile::encodeName(runDirectory());
  QDir().mkpath(runDirectory());
  struct stat info {};
  if (lstat(directory.constData(), &info) != 0 || !S_ISDIR(info.st_mode) || info.st_uid != getuid() ||
      chmod(directory.constData(), 0700) != 0) {
    return finish();
  }
  ended_ = false;
  launched_ = false;
  attempts_ = 0;
  terminal_.reset();
  emit replaced();
  setState({});
  attach();
}

void Session::attach() {
  socket_.abort();
  reader_ = {};
  socket_.connectToServer(socketPath());
}

QStringList Session::arguments(QProcessEnvironment& environment) const {
  const auto shell = userShell();
  if (spec_.kind == "shell") return settings_->markCommands() ? markedShell(scriptDirectory(), environment) : QStringList{shell, "-l"};
  // The login shell sets up PATH and the SSH agent, which an app started from
  // the desktop does not have.
  const auto command = spec_.kind != "ssh"                                 ? spec_.command
                       : settings_->marks(spec_.command, spec_.groups) ? "ssh -t " + spec_.command + " " + markedRemoteShell()
                                                                          : "ssh " + spec_.command;
  return {shell, "-l", "-i", "-c", "exec " + command};
}

void Session::launch() {
  // A shell that is resized while it starts can draw its prompt twice.
  if (!sized_) {
    waitingForSize_ = true;
    return;
  }
  launched_ = true;
  QFile::remove(socketPath());
  QProcess host;
  host.setProgram(QCoreApplication::applicationDirPath() + "/hord-host");
  const QFileInfo folder(spec_.folder);
  host.setWorkingDirectory(folder.isDir() ? spec_.folder : QDir::homePath());
  auto environment = QProcessEnvironment::systemEnvironment();
  if (!environment.contains("LANG") && !environment.contains("LC_ALL")) environment.insert("LANG", QLocale::system().name() + ".UTF-8");
  environment.remove("HORD_HOME");
  QStringList options;
  if (spec_.kind == "ssh") options << "--remote";
  if (std::exchange(restores_, false) && QFile::exists(historyPath())) options << "--history" << historyPath();
  host.setArguments(options + QStringList{socketPath(), QString::number(size_.columns), QString::number(size_.rows)} + arguments(environment));
  host.setProcessEnvironment(environment);
  host.setStandardInputFile(QProcess::nullDevice());
  host.setStandardOutputFile(QProcess::nullDevice());
  host.setStandardErrorFile(QProcess::nullDevice());
  if (!host.startDetached()) return finish();
  retry_.start(kConnectInterval);
}

void Session::write(Frame type, std::string_view body) {
  std::string frame;
  appendFrame(frame, type, body);
  socket_.write(frame.data(), static_cast<qint64>(frame.size()));
}

void Session::leaveRunning() {
  if (socket_.state() != QLocalSocket::ConnectedState) return;
  const char keep = 1;
  write(Frame::Keep, {&keep, 1});
  socket_.flush();
}

void Session::connected() {
  asking_ = false;
  colours_.clear();
  sendSettings();
}

void Session::sendSettings() {
  const char keep = settings_->keepRunning() ? 1 : 0;
  write(Frame::Keep, {&keep, 1});
  if (terminal_) terminal_->setCursorShape(settings_->cursorStyle());
  auto colours = encodeColours(settings_->terminalColours());
  if (colours == colours_) return;
  colours_ = std::move(colours);
  write(Frame::Colours, colours_);
  if (terminal_) {
    terminal_->setColours(settings_->terminalColours());
    emit updated();
  }
}

void Session::send(const QByteArray& input) {
  if (ended_) {
    if (input == "\r") start();
    return;
  }
  if (waiting()) setState({});
  write(Frame::Input, {input.constData(), static_cast<size_t>(input.size())});
}

bool Session::paste(QByteArray text, bool sure) {
  GhosttyTerminalModeConfig mode{GHOSTTY_MODE_BRACKETED_PASTE, false};
  if (terminal_) ghostty_terminal_get(terminal_->handle(), GHOSTTY_TERMINAL_DATA_MODE, &mode);
  const bool bracketed = mode.value;
  if (!sure && !bracketed && !ghostty_paste_is_safe(text.constData(), size_t(text.size()))) return false;
  QByteArray out(text.size() + 16, Qt::Uninitialized);
  size_t written = 0;
  if (ghostty_paste_encode(text.data(), size_t(text.size()), bracketed, reinterpret_cast<uint8_t*>(out.data()), size_t(out.size()), &written) == GHOSTTY_SUCCESS) {
    send(out.first(qsizetype(written)));
  }
  return true;
}

void Session::report(const QByteArray& bytes) {
  if (!ended_) write(Frame::Report, {bytes.constData(), static_cast<size_t>(bytes.size())});
}

void Session::resize(const Size& size) {
  if (sized_ && size == size_) return;
  size_ = size;
  sized_ = true;
  if (std::exchange(waitingForSize_, false)) return launch();
  askForSize();
}

// One change at a time: wrapping a long history again is slow, and sizes that
// have already been left behind are not worth it.
void Session::askForSize() {
  if (asking_ || !terminal_ || socket_.state() != QLocalSocket::ConnectedState) return;
  asking_ = true;
  asked_ = size_;
  write(Frame::Resize, encodeSize(size_));
}

void Session::close() {
  closing_ = true;
  retry_.stop();
  if (socket_.state() == QLocalSocket::ConnectedState) {
    write(Frame::End, {});
    socket_.flush();
  }
  QFile::remove(historyPath());
}

void Session::end() {
  socket_.connectToServer(socketPath());
  if (!socket_.waitForConnected(kEndWait)) return;
  close();
  // The session goes as soon as this returns, taking the socket with it.
  socket_.waitForBytesWritten(kEndWait);
}

void Session::receive() {
  const QByteArray bytes = socket_.readAll();
  const bool ok = reader_.feed({bytes.constData(), static_cast<size_t>(bytes.size())},
                               [this](Frame type, std::string_view body) { handle(type, body); });
  if (!ok) return finish();
  if (!terminal_) return;

  if (!look_.isActive()) look_.start();
  emit updated();
}

void Session::lookAtProgress() {
  if (!terminal_ || ended_) return;
  if (terminal_->busy()) {
    if (!busy_.isValid()) busy_.start();
  } else if (busy_.isValid()) {
    if (busy_.elapsed() > kWorthMentioning && !shown_ && spec_.kind != "tool") setState(tr("Done"));
    busy_.invalidate();
  }
}

void Session::handle(Frame type, std::string_view body) {
  if (ended_) return;
  switch (type) {
    case Frame::State:
      try {
        terminal_ = decodeState(body);
      } catch (const std::exception&) {
        terminal_.reset();
      }
      if (!terminal_) {
        // Left by another version of Hord. It cannot be shown, so it must not linger.
        write(Frame::End, {});
        socket_.flush();
        return finish();
      }
      listen();
      if (sized_) askForSize();
      emit replaced();
      emit titleChanged();
      break;
    case Frame::Output:
      if (terminal_) terminal_->write({reinterpret_cast<const uint8_t*>(body.data()), body.size()});
      break;
    case Frame::Input:
      if (terminal_) terminal_->noteInput(body);
      break;
    case Frame::Resize:
      if (Size size; terminal_ && decodeSize(body, size)) {
        terminal_->resize(size.columns, size.rows, size.cellWidth, size.cellHeight);
        asking_ = false;
        if (asked_ != size_) askForSize();
      }
      break;
    case Frame::Program:
      program_ = decodeNumber(body);
      break;
    case Frame::Exit:
      finish();
      break;
    default:
      break;
  }
}

void Session::listen() {
  auto* handle = terminal_->handle();
  terminal_->setColours(settings_->terminalColours());
  terminal_->setCursorShape(settings_->cursorStyle());
  terminal_->owner = this;
  const GhosttyTerminalTitleChangedFn title = [](GhosttyTerminal, void* self) {
    emit sessionOf(self)->titleChanged();
  };
  const GhosttyTerminalBellFn bell = [](GhosttyTerminal, void* self) {
    auto* session = sessionOf(self);
    if (session->spec_.kind == "tool") session->setState(tr("Waiting"));
    else if (!session->shown_) session->setState(tr("Bell"));
  };
  const GhosttyTerminalDesktopNotificationFn notify = [](GhosttyTerminal, void* self,
                                                         const GhosttyTerminalDesktopNotification*) {
    sessionOf(self)->setState(tr("Waiting"));
  };
  const GhosttyTerminalClipboardWriteFn copy = [](GhosttyTerminal, void* self, const GhosttyClipboardWrite* write) {
    // Only the terminal in front of you may change your clipboard.
    const bool allowed = sessionOf(self)->current_;
    auto result = allowed ? GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED : GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;
    for (size_t i = 0; allowed && i < write->contents_len; ++i) {
      const auto& content = write->contents[i];
      if (!QByteArrayView(content.mime.ptr, content.mime.len).startsWith("text/plain")) continue;
      emit sessionOf(self)->clipboard(QString::fromUtf8(reinterpret_cast<const char*>(content.data.ptr), content.data.len));
      result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
      break;
    }
    GhosttyClipboardWriteReply reply{};
    reply.size = sizeof reply;
    reply.result = result;
    write->reply(write, &reply);
  };
  const GhosttyTerminalRenderHoldFn hold = [](GhosttyTerminal, void* self, bool held) { emit sessionOf(self)->held(held); };
  ghostty_terminal_set(handle, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, reinterpret_cast<const void*>(hold));
  ghostty_terminal_set(handle, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, reinterpret_cast<const void*>(title));
  ghostty_terminal_set(handle, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(bell));
  ghostty_terminal_set(handle, GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, reinterpret_cast<const void*>(notify));
  ghostty_terminal_set(handle, GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, reinterpret_cast<const void*>(copy));
}

void Session::finish() {
  if (closing_ || ended_) return;
  ended_ = true;
  socket_.abort();
  busy_.invalidate();
  setState(tr("Ended"));
}

QString Session::title() const {
  GhosttyString title{};
  if (!terminal_ || ghostty_terminal_get(terminal_->handle(), GHOSTTY_TERMINAL_DATA_TITLE, &title) != GHOSTTY_SUCCESS) return {};
  return QString::fromUtf8(reinterpret_cast<const char*>(title.ptr), title.len);
}

void Session::setName(const QString& name) {
  spec_.name = name;
  emit changed();
}

void Session::setCurrent(bool current, bool shown) {
  current_ = current;
  shown_ = shown;
  if (shown && !ended_ && !waiting()) setState({});
}

bool Session::waiting() const { return state_ == tr("Waiting"); }

void Session::setState(const QString& state) {
  if (state_ == state) return;
  state_ = state;
  emit changed();
}
