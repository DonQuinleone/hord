#include "app/parts.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QLocale>
#include <QPromise>
#include <QSysInfo>
#include <QThreadPool>
#include <QTime>

#include "app/shell.h"
#include "core/terminal.h"

namespace {

// Long enough for a burst of output to end.
constexpr int kSettle = 250;
// Notices what other programs change, such as the branch.
constexpr qint64 kLook = 10000;
constexpr qint64 kTimeout = 60000;
constexpr int kLongest = 200;

QByteArray firstLine(const QString& path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readLine(4096).trimmed() : QByteArray();
}

}  // namespace

PartCommand::PartCommand(StatusPart part, QObject* parent) : QObject(parent), part_(std::move(part)) {}

PartCommand::~PartCommand() {
  if (!process_) return;
  process_->disconnect(this);
  stopInShell(process_);
}

qint64 PartCommand::due() const { return asked_.isValid() ? std::max<qint64>(0, part_.every * 1000 - asked_.elapsed()) : 0; }

void PartCommand::ask(const QString& folder) {
  if (waiting_ && asked_.elapsed() > kTimeout && process_) return stopInShell(process_);
  folder_ = folder;
  wanted_ = true;
  if (!waiting_) asked_.start();
  if (!process_) start();
  send();
}

void PartCommand::start() {
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.insert("HORD_PART", part_.command);
  process_ = startInShell("while IFS= read -r folder; do cd \"$folder\"; sh -c \"$HORD_PART\" </dev/null 2>/dev/null; printf '\\036'; done", QDir::homePath(), environment, this);
  connect(process_, &QProcess::readyReadStandardOutput, this, &PartCommand::read);
  connect(process_, &QProcess::finished, this, [this] {
    process_->deleteLater();
    process_ = nullptr;
    read_.clear();
    ready_ = waiting_ = false;
    setText({});
  });
}

void PartCommand::send() {
  // The shell's own start-up could take what is sent before it is ready.
  if (!ready_ || waiting_ || !wanted_) return;
  wanted_ = false;
  waiting_ = true;
  process_->write(QFile::encodeName(folder_).replace('\n', ' ') + '\n');
}

void PartCommand::read() {
  read_ += process_->readAllStandardOutput();
  for (qsizetype end; (end = read_.indexOf(kShellMark)) >= 0; read_.remove(0, end + 1)) {
    if (ready_) {
      waiting_ = false;
      setText(QString::fromUtf8(read_.first(end)).trimmed().section('\n', 0, 0).simplified().left(kLongest));
    }
    ready_ = true;
  }
  send();
}

void PartCommand::setText(const QString& text) {
  if (text == text_) return;
  text_ = text;
  emit answered();
}

Parts::Parts(QObject* parent) : QObject(parent) {
  settle_.setSingleShot(true);
  settle_.setInterval(kSettle);
  connect(&settle_, &QTimer::timeout, this, &Parts::refresh);
  tick_.setSingleShot(true);
  connect(&tick_, &QTimer::timeout, this, &Parts::refresh);
}

void Parts::componentComplete() {
  connect(settings_, &Settings::changed, this, &Parts::load);
  connect(workspace_, &Workspace::currentChanged, this, &Parts::follow);
  load();
  follow();
}

void Parts::load() {
  const auto parts = settings_->showStatusBar() ? settings_->statusParts() : QList<StatusPart>();
  if (parts == parts_) return;
  parts_ = parts;
  auto old = std::move(commands_);
  commands_.clear();
  QStringList ids;
  for (const auto& part : parts) {
    ids.append(part.id);
    if (part.id != "command") continue;
    const auto same = std::find_if(old.begin(), old.end(), [&](const auto& command) { return command && command->part() == part; });
    if (same != old.end()) {
      commands_.push_back(std::move(*same));
      continue;
    }
    commands_.push_back(std::make_unique<PartCommand>(part, nullptr));
    connect(commands_.back().get(), &PartCommand::answered, this, &Parts::show);
  }
  // The new values have to be there before anything shows the new parts.
  values_.clear();
  ids_ = ids;
  refresh();
  emit idsChanged();
}

void Parts::follow() {
  auto* session = workspace_->current();
  if (session == session_) return;
  if (session_) disconnect(session_, nullptr, this, nullptr);
  session_ = session;
  if (session) {
    connect(session, &Session::updated, this, [this] {
      if (!settle_.isActive() && !parts_.isEmpty()) settle_.start();
    });
  }
  branch_.clear();
  refresh();
}

void Parts::refresh() {
  if (parts_.isEmpty()) return tick_.stop();
  const bool here = session_ && session_->spec().kind != "ssh";
  const auto folder = here ? session_->folder() : QString();
  const bool moved = folder != folder_;
  folder_ = folder;
  if (std::any_of(parts_.begin(), parts_.end(), [](const StatusPart& part) { return part.id == "branch"; })) lookForBranch(folder);
  const auto now = QTime::currentTime();
  qint64 next = std::min<qint64>(kLook, 60000 - now.second() * 1000 - now.msec());
  for (const auto& command : commands_) {
    if (moved || command->due() == 0) command->ask(folder.isEmpty() ? QDir::homePath() : folder);
    next = std::min(next, command->due());
  }
  tick_.start(int(std::max<qint64>(next, kSettle)));
  show();
}

void Parts::show() {
  QVariantList values;
  auto command = commands_.begin();
  for (const auto& part : parts_) {
    QString text, icon;
    if (part.id == "branch") {
      text = branch_;
      icon = "branch";
    } else if (part.id == "folder") {
      const auto home = QDir(QDir::homePath()).canonicalPath();
      text = (folder_ + '/').startsWith(home + '/') ? '~' + folder_.mid(home.size()) : folder_;
      icon = "folder";
    } else if (part.id == "host" && session_) {
      text = session_->spec().kind == "ssh" ? session_->spec().command.section(' ', -1) : QSysInfo::machineHostName().section('.', 0, 0);
      icon = "host";
    } else if (part.id == "result" && session_ && session_->terminal()) {
      const auto status = session_->terminal()->lastStatus();
      if (session_->terminal()->running()) {
        text = tr("Running");
        icon = "running";
      } else if (status) {
        text = *status == 0 ? tr("OK") : tr("Exit %1").arg(*status);
        icon = *status == 0 ? "ok" : "failed";
      }
    } else if (part.id == "time") {
      text = QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat);
    } else if (part.id == "command") {
      text = (*command++)->text();
    }
    values.append(QVariantMap{{"text", text}, {"icon", icon}, {"spoken", text.isEmpty() || part.id == "time" ? text : part.label() + " " + text}});
  }
  if (values == values_) return;
  values_ = values;
  emit valuesChanged();
}

// Away from the window's own thread, because a folder on another computer can
// take a while to answer.
void Parts::lookForBranch(const QString& folder) {
  if (looking_) {
    lookAgain_ = true;
    return;
  }
  looking_ = true;
  auto promise = std::make_shared<QPromise<QString>>();
  auto found = promise->future();
  found.then(this, [this](const QString& branch) {
    looking_ = false;
    if (std::exchange(lookAgain_, false)) return lookForBranch(folder_);
    if (branch == branch_) return;
    branch_ = branch;
    show();
  });
  QThreadPool::globalInstance()->start([promise, folder] {
    promise->start();
    promise->addResult(branchOf(folder));
    promise->finish();
  });
}

QString Parts::branchOf(const QString& folder) {
  if (folder.isEmpty()) return {};
  for (QDir directory(folder);;) {
    const QFileInfo git(directory.filePath(".git"));
    if (git.exists()) {
      // A worktree has a file there that says where its folder is.
      const auto path = git.isDir() ? git.filePath() : directory.filePath(QFile::decodeName(firstLine(git.filePath()).mid(sizeof "gitdir: " - 1)));
      const auto head = QString::fromUtf8(firstLine(path + "/HEAD"));
      const QString branches = "ref: refs/heads/";
      return head.startsWith(branches) ? head.mid(branches.size()) : head.left(7);
    }
    if (!directory.cdUp()) return {};
  }
}
