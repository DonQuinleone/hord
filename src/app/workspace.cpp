#include "app/workspace.h"

#include "app/shell.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>

namespace {

constexpr int kSaveAfter = 200;
constexpr int kColours = 8;

const QList<Tool> kKnownTools = {
    {"Claude Code", "claude", "claude"}, {"Codex", "codex", "codex"},   {"OpenCode", "opencode", "opencode"},
    {"Gemini CLI", "gemini", "gemini"},  {"Copilot CLI", "tool", "copilot"}, {"Aider", "tool", "aider"},
};

QString newId() { return QString::number(QRandomGenerator::system()->generate64(), 36); }

}  // namespace

Workspace::Workspace(Settings* settings, QObject* parent) : QAbstractListModel(parent), settings_(settings), hosts_(this) {
  connect(&hosts_, &HostList::problem, this, &Workspace::message);
  save_.setSingleShot(true);
  save_.setInterval(kSaveAfter);
  connect(&save_, &QTimer::timeout, this, &Workspace::save);
  load();
  if (projects_.empty()) {
    projects_.push_back({tr("Home"), 0, {}, {}});
    newShell();
  }
  findTools();
  refreshHosts();
  inventories_ = settings_->ansible();
  ownTools_ = settings_->tools();
  connect(settings_, &Settings::changed, this, [this] {
    if (ownTools_ != settings_->tools()) {
      ownTools_ = settings_->tools();
      emit toolsChanged();
    }
    if (inventories_ == settings_->ansible()) return;
    inventories_ = settings_->ansible();
    refreshHosts();
  });
  connect(&hosts_, &HostList::statusChanged, this, &Workspace::inventoryStatusChanged);
}

QList<Tool> Workspace::tools() const {
  QList<Tool> result;
  for (const auto& value : settings_->tools()) {
    const auto entry = value.toObject();
    if (const auto command = entry["command"].toString(); !command.isEmpty()) {
      result.append({entry["name"].toString(command), entry["icon"].toString("tool"), command});
    }
  }
  return result + found_;
}

QStringList Workspace::toolNames() const {
  QStringList names;
  for (const auto& tool : tools()) names.append(tool.name);
  return names;
}

QStringList Workspace::foundTools() const {
  QStringList names;
  for (const auto& tool : found_) names.append(tool.name);
  return names;
}

void Workspace::openToolAt(int index, int row) {
  const auto all = tools();
  aim(row);
  if (index >= 0 && index < all.size()) openTool(all[index]);
}

Workspace::~Workspace() { save(); }

void Workspace::load() {
  QFile file(path());
  if (!file.open(QIODevice::ReadOnly)) return;
  const auto document = QJsonDocument::fromJson(file.readAll());
  readable_ = document.isObject();
  const auto root = document.object();
  for (const auto& value : root["projects"].toArray()) {
    const auto stored = value.toObject();
    projects_.push_back({stored["name"].toString(), qBound(0, stored["colour"].toInt(), kColours - 1),
                         stored["folder"].toString(), {}});
    for (const auto& item : stored["terminals"].toArray()) {
      const auto t = item.toObject();
      const auto id = t["id"].toString();
      adopt(projects_.back(), {id.isEmpty() || id.contains('/') ? newId() : id, t["name"].toString(),
                               t["kind"].toString("shell"), t["icon"].toString("shell"), t["command"].toString(),
                               stored["folder"].toString()});
    }
  }
  if (projects_.empty()) return;
  project_ = qMin<size_t>(root["project"].toInt(), projects_.size() - 1);
  session_ = root["terminal"].toInt();
  if (session_ >= project().sessions.size()) session_ = 0;
  // Terminals that were left running reconnect, whatever the setting is now.
  // The rest start when they are opened.
  for (auto& p : projects_) {
    for (auto& s : p.sessions) s->reconnect();
  }
  if (auto* session = current()) {
    session->setCurrent(true);
    session->start();
  }
}

void Workspace::leaveRunning() {
  for (const auto& p : projects_) {
    for (const auto& s : p.sessions) s->leaveRunning();
  }
}

void Workspace::save() const {
  if (!readable_) return;
  QJsonArray projects;
  for (const auto& p : projects_) {
    QJsonArray terminals;
    for (const auto& s : p.sessions) {
      const auto& spec = s->spec();
      terminals.append(QJsonObject{{"id", spec.id}, {"name", spec.name}, {"kind", spec.kind}, {"icon", spec.icon}, {"command", spec.command}});
    }
    projects.append(QJsonObject{{"name", p.name}, {"colour", p.colour}, {"folder", p.folder}, {"terminals", terminals}});
  }
  QSaveFile file(path());
  if (!file.open(QIODevice::WriteOnly)) return;
  file.write(QJsonDocument(QJsonObject{{"projects", projects}, {"project", int(project_)}, {"terminal", int(session_)}}).toJson());
  file.commit();
}

Session* Workspace::adopt(Project& project, Session::Spec spec) {
  project.sessions.push_back(std::make_unique<Session>(std::move(spec), settings_, this));
  auto* session = project.sessions.back().get();
  connect(session, &Session::changed, this, [this] {
    emit dataChanged(index(0), index(rowCount() - 1), {NameRole, StateRole});
  });
  connect(session, &Session::clipboard, this, [](const QString& text) { QGuiApplication::clipboard()->setText(text); });
  return session;
}

void Workspace::changeRows() {
  beginResetModel();
  endResetModel();
  emit currentChanged();
  save_.start();
}

Workspace::Place Workspace::at(int row) const {
  for (size_t p = 0; p < projects_.size() && row >= 0; ++p) {
    if (row == 0) return {p, 0};
    --row;
    const auto count = static_cast<int>(projects_[p].sessions.size());
    if (row < count) return {p, static_cast<size_t>(row)};
    row -= count;
  }
  return {project_, session_};
}

Session* Workspace::sessionAt(Place place) const {
  if (place.project >= projects_.size() || place.session >= projects_[place.project].sessions.size()) return nullptr;
  return projects_[place.project].sessions[place.session].get();
}

Session* Workspace::current() const { return sessionAt({project_, session_}); }

QString Workspace::projectName() const { return project_ < projects_.size() ? projects_[project_].name : QString(); }
int Workspace::projectColour() const { return project_ < projects_.size() ? projects_[project_].colour : 0; }
QStringList Workspace::colourNames() { return {tr("Teal"), tr("Orange"), tr("Green"), tr("Purple"), tr("Pink"), tr("Gold"), tr("Blue"), tr("Grey")}; }
QString Workspace::nameOfProject(int row) const { return projects_[at(row).project].name; }
int Workspace::colourOfProject(int row) const { return projects_[at(row).project].colour; }
QString Workspace::projectFolder(int row) const { return projects_[at(row).project].folder; }

QString Workspace::terminalName(int row) const {
  const auto* session = sessionAt(at(row));
  return session ? session->name() : QString();
}

void Workspace::select(size_t project, size_t session) {
  if (project >= projects_.size()) return;
  if (auto* old = current()) old->setCurrent(false);
  project_ = project;
  const auto count = projects_[project].sessions.size();
  session_ = count == 0 ? 0 : qMin(session, count - 1);
  if (auto* next = current()) {
    next->setCurrent(true);
    if (!next->ended()) next->start();
  }
  changeRows();
}

void Workspace::aim(int row) { target_ = row < 0 ? -1 : static_cast<int>(at(row).project); }

void Workspace::add(Session::Spec spec) {
  if (target_ >= 0 && target_ < projectCount()) {
    if (auto* old = current()) old->setCurrent(false);
    project_ = static_cast<size_t>(target_);
    session_ = 0;
  }
  target_ = -1;
  spec.id = newId();
  spec.folder = project().folder;
  // Tell apart terminals that would share a name.
  const auto base = spec.name;
  for (int n = 2; std::any_of(project().sessions.begin(), project().sessions.end(), [&](const auto& s) { return s->name() == spec.name; }); ++n) {
    spec.name = base + " " + QString::number(n);
  }
  adopt(project(), std::move(spec));
  select(project_, project().sessions.size() - 1);
}

void Workspace::newShell() { add({.id = {}, .name = tr("Shell"), .kind = "shell", .icon = "shell", .command = {}, .folder = {}}); }
void Workspace::openHost(const RemoteHost& host) {
  add({.id = {}, .name = host.name, .kind = "ssh", .icon = "host", .command = host.command, .folder = {}});
}
void Workspace::openTool(const Tool& tool) {
  add({.id = {}, .name = tool.name, .kind = "tool", .icon = tool.icon, .command = tool.command, .folder = {}});
}

void Workspace::newProject(const QString& name) {
  if (name.trimmed().isEmpty()) return;
  // Take the first colour that is not in use yet.
  int colour = int(projects_.size()) % kColours;
  for (int c = 0; c < kColours; ++c) {
    if (std::none_of(projects_.begin(), projects_.end(), [c](const Project& p) { return p.colour == c; })) {
      colour = c;
      break;
    }
  }
  if (auto* old = current()) old->setCurrent(false);
  projects_.push_back({name.trimmed(), colour, {}, {}});
  project_ = projects_.size() - 1;
  session_ = 0;
  newShell();
}

void Workspace::rename(const QString& name, int row) {
  auto* session = sessionAt(at(row));
  if (!session || name.trimmed().isEmpty()) return;
  session->setName(name.trimmed());
  changeRows();
}

void Workspace::renameProject(const QString& name, int row) {
  if (name.trimmed().isEmpty()) return;
  projects_[at(row).project].name = name.trimmed();
  changeRows();
}

void Workspace::setProjectColour(int colour, int row) {
  projects_[at(row).project].colour = qBound(0, colour, kColours - 1);
  changeRows();
}

void Workspace::setProjectFolder(const QString& folder, int row) {
  auto path = folder.trimmed();
  if (path.startsWith("~")) path.replace(0, 1, QDir::homePath());
  if (!path.isEmpty() && !QFileInfo(path).isDir()) return emit message(tr("No folder: %1").arg(folder));
  projects_[at(row).project].folder = path;
  changeRows();
}

void Workspace::closeTerminal(int row) {
  const auto place = at(row);
  auto* session = sessionAt(place);
  if (!session) return closeProject(row);
  session->close();
  auto& sessions = projects_[place.project].sessions;
  auto owned = std::move(sessions[place.session]);
  sessions.erase(sessions.begin() + static_cast<ptrdiff_t>(place.session));
  owned.release()->deleteLater();
  if (place.project == project_ && place.session == session_) return select(project_, session_);
  if (place.project == project_ && place.session < session_) --session_;
  changeRows();
}

void Workspace::closeProject(int row) {
  if (projects_.size() < 2) return;
  const auto closing = at(row).project;
  for (auto& session : projects_[closing].sessions) {
    session->close();
    session.release()->deleteLater();
  }
  projects_[closing].sessions.clear();
  projects_.erase(projects_.begin() + static_cast<ptrdiff_t>(closing));
  if (closing != project_) {
    if (closing < project_) --project_;
    return changeRows();
  }
  project_ = qMin(project_, projects_.size() - 1);
  session_ = 0;
  select(project_, 0);
}

void Workspace::step(int by) {
  const auto count = static_cast<int>(project().sessions.size());
  if (count) select(project_, static_cast<size_t>((static_cast<int>(session_) + by + count) % count));
}

void Workspace::stepProject(int by) {
  const auto count = static_cast<int>(projects_.size());
  select(static_cast<size_t>((static_cast<int>(project_) + by + count) % count), 0);
}

void Workspace::selectTerminal(int number) {
  if (number >= 1 && static_cast<size_t>(number) <= project().sessions.size()) select(project_, static_cast<size_t>(number - 1));
}

void Workspace::selectRow(int row) {
  const auto place = at(row);
  select(place.project, place.session);
}

int Workspace::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) return 0;
  size_t rows = projects_.size();
  for (const auto& p : projects_) rows += p.sessions.size();
  return static_cast<int>(rows);
}

QVariant Workspace::data(const QModelIndex& index, int role) const {
  int row = index.row();
  for (size_t p = 0; p < projects_.size() && row >= 0; ++p) {
    const auto& project = projects_[p];
    if (role == ColourRole && row <= static_cast<int>(project.sessions.size())) return project.colour;
    if (row == 0) {
      switch (role) {
        case KindRole: return "project";
        case NameRole: return project.name;
        case CountRole: return static_cast<int>(project.sessions.size());
        case CurrentRole: return p == project_ && project.sessions.empty();
        case NumberRole: return 0;
        default: return QString();
      }
    }
    --row;
    if (row < static_cast<int>(project.sessions.size())) {
      const auto& session = *project.sessions[static_cast<size_t>(row)];
      switch (role) {
        case KindRole: return "terminal";
        case NameRole: return session.name();
        case IconRole: return session.icon();
        case StateRole: return session.state();
        case CountRole: return 0;
        case NumberRole: return row + 1;
        case CurrentRole: return p == project_ && static_cast<size_t>(row) == session_;
        default: return {};
      }
    }
    row -= static_cast<int>(project.sessions.size());
  }
  return {};
}

QHash<int, QByteArray> Workspace::roleNames() const {
  return {{KindRole, "kind"},   {NameRole, "name"},   {ColourRole, "colour"}, {IconRole, "icon"},
          {StateRole, "state"}, {CountRole, "count"}, {CurrentRole, "current"}, {NumberRole, "number"}};
}

void Workspace::refreshHosts() { hosts_.refresh(settings_->ansible()); }

void Workspace::findTools() {
  const auto shell = userShell();
  QStringList checks;
  for (const auto& tool : kKnownTools) checks.append("command -v " + tool.command + " >/dev/null 2>&1 && echo hord-tool:" + tool.command);
  auto* process = new QProcess(this);
  process->setStandardInputFile(QProcess::nullDevice());
  // An interactive shell would take over the terminal that Hord was started from.
  process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
  connect(process, &QProcess::finished, this, [this, process] {
    const auto lines = QString::fromUtf8(process->readAllStandardOutput()).split('\n');
    for (const auto& tool : kKnownTools) {
      if (lines.contains("hord-tool:" + tool.command)) found_.append(tool);
    }
    emit toolsChanged();
    process->deleteLater();
  });
  process->start(shell, {"-l", "-i", "-c", checks.join("; ")});
}
