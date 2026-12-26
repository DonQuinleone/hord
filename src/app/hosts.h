#pragma once

#include <optional>

#include <QList>
#include <QObject>
#include <QStringList>

struct RemoteHost {
  QString name;
  QString source;   // where it was found, such as "Ansible · webservers"
  QString command;  // the arguments for ssh
  bool operator==(const RemoteHost&) const = default;
};

namespace hosts {

QList<RemoteHost> fromSshConfig(const QString& path, const QString& sshDirectory);
QList<RemoteHost> fromKnownHosts(const QString& path);
// Reads the output of `ansible-inventory --list`.
QList<RemoteHost> fromAnsible(const QByteArray& json);
// Reads "host", "user@host" or "user@host:port" as someone would type it.
std::optional<RemoteHost> typed(const QString& text);
// Earlier lists win when a host appears twice.
QList<RemoteHost> merge(const QList<QList<RemoteHost>>& lists);

}  // namespace hosts

class HostList : public QObject {
  Q_OBJECT

 public:
  using QObject::QObject;
  const QList<RemoteHost>& all() const { return all_; }
  void refresh(const QStringList& ansible);
  // What came of each inventory, such as "8 hosts".
  const QStringList& status() const { return status_; }

 signals:
  void changed();
  void statusChanged();
  void problem(const QString& text);

 private:
  void rebuild();
  QList<RemoteHost> all_, ssh_, known_;
  QList<QList<RemoteHost>> ansible_;
  QStringList status_;
  int generation_ = 0;
};
