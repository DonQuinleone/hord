#include "app/hosts.h"

#include "app/shell.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

namespace {

constexpr int kAnsibleTimeout = 30000;
constexpr int kMaxIncludes = 16;

// Names reach a shell command line, so anything unusual is left out.
bool safe(const QString& text) {
  static const QRegularExpression allowed("\\A[A-Za-z0-9_][A-Za-z0-9._:%-]*\\z");
  return allowed.match(text).hasMatch();
}

QStringList words(const QString& line) {
  static const QRegularExpression word("\"([^\"]*)\"|([^\\s\"]+)");
  QStringList result;
  for (auto it = word.globalMatch(line); it.hasNext();) {
    const auto match = it.next();
    if (match.captured(1).startsWith('#') || match.captured(2).startsWith('#')) break;
    result.append(match.captured(1) + match.captured(2));
  }
  return result;
}

void readSshConfig(const QString& path, const QString& directory, int depth, QList<RemoteHost>& out) {
  QFile file(path);
  if (depth > kMaxIncludes || !QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) return;
  for (const auto& raw : QString::fromUtf8(file.readAll()).split('\n')) {
    // The keyword may be followed by "=" as well as by spaces.
    static const QRegularExpression setting("\\A\\s*(\\w+)(?:\\s*=\\s*|\\s+)(.*)");
    const auto match = setting.match(raw);
    const auto keyword = match.captured(1).toLower();
    const auto parts = words(match.captured(2));
    if (keyword == "include") {
      for (auto pattern : parts) {
        if (pattern.startsWith("~/")) pattern.replace(0, 1, QDir::homePath());
        const QFileInfo info(QDir(directory), pattern);
        for (const auto& name : info.dir().entryList({info.fileName()}, QDir::Files | QDir::Hidden, QDir::Name)) {
          readSshConfig(info.dir().filePath(name), directory, depth + 1, out);
        }
      }
    } else if (keyword == "host") {
      for (const auto& name : parts) {
        if (safe(name)) out.append({name, "SSH config", name});
      }
    }
  }
}

}  // namespace

QList<RemoteHost> hosts::fromSshConfig(const QString& path, const QString& sshDirectory) {
  QList<RemoteHost> result;
  readSshConfig(path, sshDirectory, 0, result);
  return result;
}

QList<RemoteHost> hosts::fromKnownHosts(const QString& path) {
  QList<RemoteHost> result;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return result;
  static const QRegularExpression withPort("\\A\\[(.+)\\]:(\\d+)\\z");
  static const QRegularExpression address("\\A[0-9.]+\\z|:");
  for (const auto& line : QString::fromUtf8(file.readAll()).split('\n')) {
    if (line.isEmpty() || line.startsWith('#') || line.startsWith('@') || line.startsWith('|')) continue;
    for (const auto& entry : line.section(' ', 0, 0).split(',')) {
      const auto match = withPort.match(entry);
      const auto name = match.hasMatch() ? match.captured(1) : entry;
      if (!safe(name) || address.match(name).hasMatch()) continue;
      result.append({name, "Known hosts", match.hasMatch() ? "-p " + match.captured(2) + " " + name : name});
    }
  }
  return result;
}

QList<RemoteHost> hosts::fromAnsible(const QByteArray& json) {
  const auto root = QJsonDocument::fromJson(json).object();
  const auto variables = root["_meta"].toObject()["hostvars"].toObject();
  QMap<QString, QString> groups;
  for (auto it = root.begin(); it != root.end(); ++it) {
    if (it.key() == "_meta") continue;
    for (const auto& host : it.value().toObject()["hosts"].toArray()) {
      auto& group = groups[host.toString()];
      if (group.isEmpty()) group = it.key();
    }
  }
  QList<RemoteHost> result;
  for (auto it = groups.begin(); it != groups.end(); ++it) {
    const auto vars = variables[it.key()].toObject();
    if (const auto connection = vars["ansible_connection"].toString("ssh"); !connection.contains("ssh") && connection != "smart") continue;
    const auto address = vars["ansible_host"].toString(it.key());
    const auto user = vars["ansible_user"].toString();
    const auto port = vars["ansible_port"].toVariant().toInt();
    if (!safe(address) || (!user.isEmpty() && !safe(user))) continue;
    const auto command = (port > 0 && port < 65536 ? QString("-p %1 ").arg(port) : QString()) +
                         (user.isEmpty() ? QString() : "-l " + user + " ") + address;
    const auto group = it.value() == "ungrouped" || it.value() == "all" ? QString() : " · " + it.value();
    result.append({it.key(), "Ansible" + group, command});
  }
  return result;
}

std::optional<RemoteHost> hosts::typed(const QString& text) {
  static const QRegularExpression pattern("\\A(?:([^@:]+)@)?([^@:]+)(?::(\\d{1,5}))?\\z");
  const auto match = pattern.match(text.trimmed());
  const auto user = match.captured(1), address = match.captured(2), port = match.captured(3);
  if (!match.hasMatch() || !safe(address) || (!user.isEmpty() && !safe(user)) || port.toInt() > 65535) return {};
  return RemoteHost{address, {}, (port.isEmpty() ? QString() : "-p " + port + " ") + (user.isEmpty() ? QString() : "-l " + user + " ") + address};
}

QList<RemoteHost> hosts::merge(const QList<QList<RemoteHost>>& lists) {
  QList<RemoteHost> result;
  QSet<QString> seen;
  for (const auto& list : lists) {
    for (const auto& host : list) {
      if (seen.contains(host.name)) continue;
      seen.insert(host.name);
      result.append(host);
    }
  }
  return result;
}

void HostList::rebuild() {
  auto lists = ansible_;
  lists.append(ssh_);
  lists.append(known_);
  auto next = hosts::merge(lists);
  if (next == all_) return;
  all_ = std::move(next);
  emit changed();
}

void HostList::refresh(const QStringList& ansible) {
  const auto directory = QDir::homePath() + "/.ssh";
  ssh_ = hosts::fromSshConfig(directory + "/config", directory);
  known_ = hosts::fromKnownHosts(directory + "/known_hosts");
  const int generation = ++generation_;
  ansible_ = QList<QList<RemoteHost>>(ansible.size());
  status_ = QStringList(ansible.size(), tr("Reading"));
  emit statusChanged();
  rebuild();

  const auto shell = userShell();
  for (qsizetype i = 0; i < ansible.size(); ++i) {
    const QFileInfo path(ansible[i]);
    auto* process = new QProcess(this);
    // A project folder uses its own ansible.cfg. Anything else is an inventory.
    auto command = QString("exec ansible-inventory --list");
    if (path.isDir() && QFile::exists(path.filePath() + "/ansible.cfg")) {
      process->setWorkingDirectory(path.filePath());
    } else {
      process->setWorkingDirectory(path.absolutePath());
      auto environment = QProcessEnvironment::systemEnvironment();
      environment.insert("ANSIBLE_INVENTORY", path.absoluteFilePath());
      process->setProcessEnvironment(environment);
    }
    process->setStandardInputFile(QProcess::nullDevice());
    // An interactive shell would take over the terminal that Hord was started from.
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    connect(process, &QProcess::finished, this, [=, this](int code) {
      process->deleteLater();
      if (generation != generation_) return;
      if (code == 0) ansible_[i] = hosts::fromAnsible(process->readAllStandardOutput());
      const auto count = ansible_[i].size();
      status_[i] = code != 0 ? tr("Cannot be read") : count == 1 ? tr("1 host") : tr("%1 hosts").arg(count);
      emit statusChanged();
      if (code != 0) return emit problem(tr("Ansible inventory: %1").arg(path.fileName()));
      rebuild();
    });
    QTimer::singleShot(kAnsibleTimeout, process, &QProcess::kill);
    process->start(shell, {"-l", "-i", "-c", command});
  }
}
