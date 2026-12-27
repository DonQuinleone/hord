#include "app/hosts.h"

#include "app/shell.h"

#include <signal.h>

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

namespace {

constexpr int kTimeout = 30000;
constexpr int kMaxIncludes = 16;

// Names reach a shell command line, so anything unusual is left out.
bool safe(const QString& text) {
  static const QRegularExpression allowed("\\A[A-Za-z0-9_][A-Za-z0-9._:%-]*\\z");
  return allowed.match(text).hasMatch();
}

std::optional<QString> sshArguments(const QString& address, const QString& user = {}, int port = 0) {
  if (!safe(address) || (!user.isEmpty() && !safe(user))) return {};
  return (port > 0 && port < 65536 ? QString("-p %1 ").arg(port) : QString()) + (user.isEmpty() ? QString() : "-l " + user + " ") + address;
}

QString firstLabel(const QString& name) { return name.section('.', 0, 0); }

// A host with Ansible's variables for reaching it.
std::optional<RemoteHost> withVariables(const QString& name, const QJsonObject& variables) {
  if (const auto connection = variables["ansible_connection"].toString("ssh"); !connection.contains("ssh") && connection != "smart") return {};
  const auto command = sshArguments(variables["ansible_host"].toString(name), variables["ansible_user"].toString(), variables["ansible_port"].toVariant().toInt());
  if (!command) return {};
  return RemoteHost{name, {}, *command};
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
  QMap<QString, QStringList> parents, groups;
  for (auto it = root.begin(); it != root.end(); ++it) {
    for (const auto& child : it.value().toObject()["children"].toArray()) parents[child.toString()].append(it.key());
  }
  for (auto it = root.begin(); it != root.end(); ++it) {
    if (it.key() == "_meta") continue;
    for (const auto& host : it.value().toObject()["hosts"].toArray()) {
      // The group itself, then every group that contains it.
      auto& all = groups[host.toString()];
      QStringList next{it.key()};
      while (!next.isEmpty()) {
        const auto group = next.takeFirst();
        if (all.contains(group)) continue;
        all.append(group);
        next.append(parents[group]);
      }
    }
  }
  QList<RemoteHost> result;
  for (auto it = groups.begin(); it != groups.end(); ++it) {
    auto host = withVariables(it.key(), variables[it.key()].toObject());
    if (!host) continue;
    host->source = "Ansible";
    for (const auto& group : it.value()) {
      if (group == "all" || group == "ungrouped") continue;
      host->groups.append("Ansible · " + group);
      if (host->groups.size() == 1) host->source = host->groups[0];
    }
    result.append(*host);
  }
  return result;
}

namespace {

// An address that another machine can use, without the size of its network.
QString reachable(const QString& text) {
  const auto address = text.section('/', 0, 0);
  const QHostAddress ip(address);
  if (ip.isNull()) return address.contains('.') ? address : QString();
  return ip.isLoopback() || ip.isLinkLocal() ? QString() : address;
}

// Finds a server's address. Each provider keeps it somewhere else, so this
// goes from the most public to the least.
QString addressIn(const QJsonValue& value) {
  static const QStringList keys{"fqdn", "public_ip", "public_ip_address", "access_public_ipv4", "ipv4_address", "access_ip_v4", "default_ipv4_address", "default_ip_address",
                                "main_ip", "ip_address", "public_ips", "ip_addresses", "ipv4_addresses", "network_interface", "access_config", "nat_ip", "address", "addresses",
                                "network_ip", "private_ip", "private_ip_address", "ipv6_address"};
  if (value.isString()) return reachable(value.toString());
  if (value.isArray()) {
    for (const auto& entry : value.toArray()) {
      if (const auto address = addressIn(entry); !address.isEmpty()) return address;
    }
  }
  if (value.isObject()) {
    const auto object = value.toObject();
    for (const auto& key : keys) {
      if (const auto address = addressIn(object[key]); !address.isEmpty()) return address;
    }
  }
  return {};
}

}  // namespace

QList<RemoteHost> hosts::fromTerraform(const QByteArray& json) {
  static const QSet<QString> servers{"aws_instance", "aws_lightsail_instance", "aws_spot_instance_request", "azurerm_linux_virtual_machine", "civo_instance", "digitalocean_droplet",
                                     "equinix_metal_device", "exoscale_compute_instance", "google_compute_instance", "hcloud_server", "incus_instance", "katapult_virtual_machine",
                                     "libvirt_domain", "linode_instance", "lxd_instance", "oci_core_instance", "openstack_compute_instance_v2", "proxmox_lxc",
                                     "proxmox_virtual_environment_container", "proxmox_virtual_environment_vm", "proxmox_vm_qemu", "scaleway_instance_server", "upcloud_server",
                                     "vsphere_virtual_machine", "vultr_bare_metal_server", "vultr_instance"};
  QList<RemoteHost> result;
  for (const auto& value : QJsonDocument::fromJson(json).object()["resources"].toArray()) {
    const auto resource = value.toObject();
    const auto type = resource["type"].toString();
    // The Ansible provider's way to describe any host.
    const bool described = type == "ansible_host";
    if (resource["mode"].toString() != "managed" || (!described && !servers.contains(type))) continue;
    for (const auto& entry : resource["instances"].toArray()) {
      const auto attributes = entry.toObject()["attributes"].toObject();
      if (described) {
        auto host = withVariables(attributes["name"].toString(), attributes["variables"].toObject());
        if (!host) continue;
        for (const auto& group : attributes["groups"].toArray()) host->groups.append("Terraform · " + group.toString());
        host->source = host->groups.value(0, "Terraform");
        result.append(*host);
        continue;
      }
      QString name;
      for (const auto& key : {"name", "hostname", "label", "display_name"}) {
        if (name.isEmpty()) name = attributes[QLatin1String(key)].toString();
      }
      if (name.isEmpty()) name = attributes["tags"].toObject()["Name"].toString();
      if (name.isEmpty()) name = QStringList{resource["name"].toString(), entry.toObject()["index_key"].toVariant().toString()}.join('-');
      if (const auto command = sshArguments(addressIn(attributes))) result.append({name, "Terraform", *command});
    }
  }
  return result;
}

std::optional<QList<RemoteHost>> hosts::fromTailscale(const QByteArray& json) {
  const auto root = QJsonDocument::fromJson(json).object();
  if (root["BackendState"].toString() != "Running") return {};
  const bool named = root["CurrentTailnet"].toObject()["MagicDNSEnabled"].toBool();
  QList<RemoteHost> result;
  for (const auto& value : root["Peer"].toObject()) {
    const auto peer = value.toObject();
    const auto system = peer["OS"].toString().toLower();
    auto name = peer["DNSName"].toString();
    if (name.endsWith('.')) name.chop(1);
    // Phones have nothing to connect to, and nor do Mullvad's exit nodes.
    if (system == "ios" || system == "android" || system == "tvos" || name.endsWith(".mullvad.ts.net")) continue;
    const auto command = sshArguments(named && !name.isEmpty() ? name : peer["TailscaleIPs"].toArray()[0].toString());
    if (!command) continue;
    RemoteHost host{name.isEmpty() ? peer["HostName"].toString() : firstLabel(name), "Tailscale", *command};
    for (const auto& tag : peer["Tags"].toArray()) host.groups.append("Tailscale · " + tag.toString().section(':', 1));
    if (!host.groups.isEmpty()) host.source = host.groups[0];
    result.append(host);
  }
  std::sort(result.begin(), result.end(), [](const RemoteHost& a, const RemoteHost& b) { return a.name < b.name; });
  return result;
}

std::optional<QList<RemoteHost>> hosts::fromNetBird(const QByteArray& json) {
  const auto document = QJsonDocument::fromJson(json);
  if (!document.isObject()) return {};
  QList<RemoteHost> result;
  for (const auto& value : document["peers"]["details"].toArray()) {
    const auto peer = value.toObject();
    const auto name = peer["fqdn"].toString();
    const auto command = sshArguments(name.isEmpty() ? peer["netbirdIp"].toString().section('/', 0, 0) : name);
    if (command) result.append({name.isEmpty() ? *command : firstLabel(name), "NetBird", *command});
  }
  return result;
}

QList<RemoteHost> hosts::fromCoder(const QByteArray& json) {
  QList<RemoteHost> result;
  for (const auto& value : QJsonDocument::fromJson(json).array()) {
    const auto workspace = value.toObject();
    const auto name = workspace["name"].toString(), owner = workspace["owner_name"].toString();
    if (!safe(name) || !safe(owner)) continue;
    // What `coder config-ssh` sets up. Coder's own tunnel proves who is at the far end.
    result.append({name, "Coder",
                   QString("-o ProxyCommand=\"coder ssh --stdio %1/%2\" -o ConnectTimeout=0 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR coder.%2").arg(owner, name)});
  }
  return result;
}

QList<RemoteHost> hosts::fromCommand(const QByteArray& output) {
  if (output.trimmed().startsWith('{')) {
    auto result = fromAnsible(output);
    for (auto& host : result) {
      host.groups.clear();
      host.source.clear();
    }
    return result;
  }
  QList<RemoteHost> result;
  for (const auto& line : QString::fromUtf8(output).split('\n')) {
    const auto text = line.simplified();
    auto host = typed(text.section(' ', 0, 0));
    if (!host || text.startsWith('#')) continue;
    if (const auto name = text.section(' ', 1); !name.isEmpty()) host->name = name;
    result.append(*host);
  }
  return result;
}

std::optional<RemoteHost> hosts::typed(const QString& text) {
  static const QRegularExpression pattern("\\A(?:([^@:]+)@)?([^@:]+)(?::(\\d{1,5}))?\\z");
  const auto match = pattern.match(text.trimmed());
  const auto address = match.captured(2);
  const int port = match.captured(3).toInt();
  const auto command = sshArguments(address, match.captured(1), port);
  if (!match.hasMatch() || !command || port > 65535) return {};
  return RemoteHost{address, {}, *command};
}

QList<RemoteHost> hosts::merge(const QList<QList<RemoteHost>>& lists) {
  QList<RemoteHost> result;
  QHash<QString, qsizetype> seen;
  for (const auto& list : lists) {
    for (const auto& host : list) {
      if (const auto it = seen.constFind(host.name); it != seen.cend()) {
        for (const auto& group : host.groups) {
          if (!result[*it].groups.contains(group)) result[*it].groups.append(group);
        }
        continue;
      }
      seen.insert(host.name, result.size());
      result.append(host);
    }
  }
  return result;
}

QString HostSource::label() const {
  static const QHash<QString, QString> names{{"ssh-config", "SSH config"}, {"known-hosts", "Known hosts"}, {"ansible", "Ansible"}, {"terraform", "Terraform"},
                                             {"tailscale", "Tailscale"},   {"netbird", "NetBird"},         {"coder", "Coder"}};
  if (from == "command") return name;
  return path.isEmpty() ? names.value(from, from) : names.value(from, from) + " " + path;
}

// Each program leads a session of its own, so this ends whatever it started too.
static void stop(QProcess* process) {
  if (const auto id = pid_t(process->processId()); id > 0) ::kill(-id, SIGKILL);
  process->kill();
}

void HostList::refresh(const QList<HostSource>& sources) {
  ++generation_;
  for (auto* process : findChildren<QProcess*>()) stop(process);
  found_ = QList<QList<RemoteHost>>(sources.size());
  status_ = QStringList(sources.size(), tr("Reading"));
  if (sources.isEmpty() && !all_.isEmpty()) {
    all_.clear();
    emit changed();
  }
  const auto directory = QDir::homePath() + "/.ssh";
  for (qsizetype i = 0; i < sources.size(); ++i) {
    const auto& source = sources[i];
    const bool config = source.from == "ssh-config";
    if (!config && source.from != "known-hosts") {
      run(i, source);
      continue;
    }
    const auto file = directory + (config ? "/config" : "/known_hosts");
    if (!QFile::exists(file)) failed(i, source, tr("Not found"));
    else found(i, source, config ? hosts::fromSshConfig(file, directory) : hosts::fromKnownHosts(file));
  }
  emit statusChanged();
}

void HostList::found(qsizetype index, const HostSource& source, QList<RemoteHost> hosts) {
  const auto label = source.label();
  for (auto& host : hosts) {
    if (host.source.isEmpty()) host.source = label;
    host.groups.append(label);
  }
  status_[index] = hosts.size() == 1 ? tr("1 host") : tr("%1 hosts").arg(hosts.size());
  found_[index] = std::move(hosts);
  if (auto next = hosts::merge(found_); next != all_) {
    all_ = std::move(next);
    emit changed();
  }
  emit statusChanged();
}

void HostList::failed(qsizetype index, const HostSource& source, const QString& why) {
  status_[index] = why;
  emit statusChanged();
  emit problem(source.label() + ": " + why);
}

namespace {

// Printed before the output, because a shell may greet the user first.
constexpr char kStart = 0x1e;

QString scriptFor(const HostSource& source) {
  if (source.from == "ansible") return "exec ansible-inventory --list";
  if (source.from == "terraform") {
    // The lock file says which of the two programs the folder belongs to.
    return "if command -v tofu >/dev/null && ! { command -v terraform >/dev/null && grep -qs registry.terraform.io .terraform.lock.hcl; }; "
           "then exec tofu state pull; else exec terraform state pull; fi";
  }
  if (source.from == "tailscale") {
    return "PATH=$PATH:/Applications/Tailscale.app/Contents/MacOS; if command -v tailscale >/dev/null; then exec tailscale status --json; else exec Tailscale status --json; fi";
  }
  if (source.from == "netbird") return "exec netbird status --json";
  if (source.from == "coder") return "exec coder list --output json";
  return source.command;
}

// What went wrong: the first error, or else the first warning, or else the last
// thing the program said.
QString complaint(const QByteArray& errors) {
  static const QRegularExpression colour("\x1b\\[[0-9;]*m"), box("\\A[│╷╵ ]+"), labelled("\\A\\[?(error|fatal|warning)\\]?: *(.+)", QRegularExpression::CaseInsensitiveOption);
  QString error, warning, last;
  for (const auto& line : QString::fromUtf8(errors).remove(colour).split('\n')) {
    const auto text = line.simplified().remove(box);
    if (text.isEmpty() || text.contains("job control") || text.contains("terminal process group")) continue;
    last = text;
    const auto match = labelled.match(text);
    auto& kind = match.captured(1).toLower() == "warning" ? warning : error;
    if (match.hasMatch() && kind.isEmpty()) kind = match.captured(2);
  }
  const auto result = !error.isEmpty() ? error : !warning.isEmpty() ? warning : last;
  return result.size() > 160 ? result.left(159) + "…" : result;
}

}  // namespace

void HostList::run(qsizetype index, const HostSource& source) {
  auto* process = new QProcess(this);
  auto environment = QProcessEnvironment::systemEnvironment();
  if (!source.path.isEmpty()) {
    const QFileInfo path(source.path.startsWith('~') ? QDir::homePath() + source.path.mid(1) : source.path);
    if (!path.exists()) {
      delete process;
      return failed(index, source, tr("Not found"));
    }
    if (source.from == "terraform" && path.isFile()) {
      delete process;
      QFile file(path.filePath());
      if (!file.open(QIODevice::ReadOnly)) return failed(index, source, file.errorString());
      return found(index, source, hosts::fromTerraform(file.readAll()));
    }
    const bool project = source.from == "terraform" || QFile::exists(path.filePath() + "/ansible.cfg");
    process->setWorkingDirectory(path.isDir() && project ? path.filePath() : path.absolutePath());
    // A project folder uses its own ansible.cfg. Anything else is an inventory.
    if (!project) environment.insert("ANSIBLE_INVENTORY", path.absoluteFilePath());
  }
  // Every shell reads this in the same way, whatever its own rules for quoting.
  environment.insert("HORD_READ_HOSTS", "printf '\\036'; " + scriptFor(source));
  process->setProcessEnvironment(environment);
  process->setStandardInputFile(QProcess::nullDevice());
  // An interactive shell would take over the terminal that Hord was started from.
  process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
  connect(process, &QProcess::finished, this, [=, this, generation = generation_](int code, QProcess::ExitStatus status) {
    process->deleteLater();
    if (generation != generation_) return;
    const auto all = process->readAllStandardOutput();
    const auto output = all.mid(all.indexOf(kStart) + 1);
    if (status == QProcess::CrashExit) return failed(index, source, tr("No answer after %1 seconds").arg(kTimeout / 1000));
    if (code == 127) return failed(index, source, tr("Not installed"));
    const auto why = complaint(process->readAllStandardError());
    if (code != 0) return failed(index, source, why.isEmpty() ? tr("Cannot be read") : why);
    if (source.from == "tailscale" || source.from == "netbird") {
      const auto peers = source.from == "tailscale" ? hosts::fromTailscale(output) : hosts::fromNetBird(output);
      return peers ? found(index, source, *peers) : failed(index, source, tr("Not connected"));
    }
    const auto hosts = source.from == "ansible"     ? hosts::fromAnsible(output)
                       : source.from == "terraform" ? hosts::fromTerraform(output)
                       : source.from == "coder"     ? hosts::fromCoder(output)
                                                    : hosts::fromCommand(output);
    // Ansible calls an inventory that it cannot read empty.
    if (hosts.isEmpty() && !why.isEmpty()) return failed(index, source, why);
    found(index, source, hosts);
  });
  QTimer::singleShot(kTimeout, process, [process] { stop(process); });
  process->start(userShell(), {"-l", "-i", "-c", "exec sh -c \"$HORD_READ_HOSTS\""});
}
