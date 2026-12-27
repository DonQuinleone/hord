#pragma once

#include <optional>

#include <QList>
#include <QObject>
#include <QStringList>

struct RemoteHost {
  QString name;
  QString source;   // where it was found, such as "Ansible · webservers"
  QString command;  // the arguments for ssh
  QStringList groups = {};  // everything it belongs to, as the settings name it
  bool operator==(const RemoteHost&) const = default;
};

// Somewhere to read hosts from, as the settings describe it.
struct HostSource {
  QString from;     // "ssh-config", "known-hosts", "ansible", "terraform", "tailscale", "netbird", "coder" or "command"
  QString path;     // for Ansible and Terraform
  QString name;     // for a command
  QString command;
  // What it is called in the settings and in lists of hosts.
  QString label() const;
  bool operator==(const HostSource&) const = default;
};

namespace hosts {

QList<RemoteHost> fromSshConfig(const QString& path, const QString& sshDirectory);
QList<RemoteHost> fromKnownHosts(const QString& path);
// Reads the output of `ansible-inventory --list`.
QList<RemoteHost> fromAnsible(const QByteArray& json);
// Reads the state of Terraform or OpenTofu, as `state pull` prints it.
QList<RemoteHost> fromTerraform(const QByteArray& json);
// Reads the output of `status --json`, or nothing when it is not connected.
std::optional<QList<RemoteHost>> fromTailscale(const QByteArray& json);
std::optional<QList<RemoteHost>> fromNetBird(const QByteArray& json);
// Reads the output of `coder list --output json`.
QList<RemoteHost> fromCoder(const QByteArray& json);
// Reads a dynamic Ansible inventory, or lines with a host as someone would
// type it and, if they like, a name for it.
QList<RemoteHost> fromCommand(const QByteArray& output);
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
  void refresh(const QList<HostSource>& sources);
  // What came of each source, such as "8 hosts".
  const QStringList& status() const { return status_; }

 signals:
  void changed();
  void statusChanged();
  void problem(const QString& text);

 private:
  void run(qsizetype index, const HostSource& source);
  void found(qsizetype index, const HostSource& source, QList<RemoteHost> hosts);
  void failed(qsizetype index, const HostSource& source, const QString& why);
  QList<RemoteHost> all_;
  QList<QList<RemoteHost>> found_;
  QStringList status_;
  int generation_ = 0;
};
