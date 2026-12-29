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
    {"Claude Code", "claude", "claude"},
    {"Codex", "codex", "codex"},
    {"OpenCode", "opencode", "opencode"},
    {"Gemini CLI", "gemini", "gemini"},
    {"GitHub Copilot", "copilot", "copilot"},
    {"Cursor", "cursor", "cursor-agent"},
    {"Amp", "amp", "amp"},
    {"Grok", "grok", "grok"},
    {"Junie", "junie", "junie"},
    {"Kiro", "kiro", "kiro-cli"},
    {"Mistral Vibe", "mistral", "vibe"},
    {"Qwen Code", "qwen", "qwen"},
    {"Kimi", "kimi", "kimi"},
    {"Kilo Code", "kilocode", "kilocode"},
    {"Cline", "cline", "cline"},
    {"Goose", "goose", "goose session"},
    {"OpenHands", "openhands", "openhands"},
    {"Pi", "pi", "pi"},
    {"CodeBuddy", "codebuddy", "codebuddy"},
    {"Aider", "tool", "aider"},
    {"Crush", "tool", "crush"},
    {"Droid", "tool", "droid"},
    {"Auggie", "tool", "auggie"},
};

QString fullPath(const QString& path) { return path.startsWith("~") ? QDir::homePath() + path.mid(1) : path; }

QString newId() { return QString::number(QRandomGenerator::system()->generate64(), 36); }

}  // namespace

Workspace::Workspace(Settings* settings, QObject* parent) : QAbstractListModel(parent), settings_(settings), hosts_(this) {
  connect(&hosts_, &HostList::problem, this, &Workspace::message);
  save_.setSingleShot(true);
  save_.setInterval(kSaveAfter);
  connect(&save_, &QTimer::timeout, this, &Workspace::save);
  load();
  findTools();
  refreshHosts();
  hostSources_ = settings_->hostSources();
  ownTools_ = settings_->tools();
  connect(settings_, &Settings::changed, this, [this] {
    if (ownTools_ != settings_->tools()) {
      ownTools_ = settings_->tools();
      emit toolsChanged();
    }
    if (hostSources_ == settings_->hostSources()) return;
    hostSources_ = settings_->hostSources();
    refreshHosts();
  });
  connect(&hosts_, &HostList::statusChanged, this, &Workspace::hostsChanged);
}

QList<Tool> Workspace::ownTools() const {
  QList<Tool> result;
  for (const auto& value : settings_->tools()) {
    const auto entry = value.toObject();
    const auto command = entry["command"].toString();
    if (command.isEmpty()) continue;
    auto icon = entry["icon"].toString("tool");
    // Another way to start a tool that Hord knows gets the same logo.
    const auto program = command.section(' ', 0, 0).section('/', -1);
    for (const auto& known : kKnownTools) {
      if (icon == "tool" && known.command.section(' ', 0, 0) == program) icon = known.icon;
    }
    result.append({entry["name"].toString(command), icon, command});
  }
  return result;
}

QStringList Workspace::toolNames() const {
  QStringList names;
  for (const auto& tool : tools()) names.append(tool.name);
  return names;
}

void Workspace::openToolAt(int index, int row) {
  const auto all = tools();
  aim(row);
  if (index >= 0 && index < all.size()) openTool(all[index]);
}

void Workspace::openPreferredTool() {
  const auto all = tools();
  if (all.isEmpty()) return emit message(tr("No AI tools found"));
  const auto preferred = std::find_if(all.begin(), all.end(), [this](const Tool& tool) { return tool.name == settings_->tool(); });
  openTool(preferred == all.end() ? all.first() : *preferred);
}

Workspace::~Workspace() {
  save();
  if (readable_) saveHistory();
}

void Workspace::load() {
  QFile file(path());
  QJsonObject root;
  if (file.open(QIODevice::ReadOnly)) {
    const auto document = QJsonDocument::fromJson(file.readAll());
    readable_ = document.isObject();
    root = document.object();
  }
  for (const auto& value : root["projects"].toArray()) {
    const auto stored = value.toObject();
    projects_.push_back({.name = stored["name"].toString(),
                         .colour = qBound(0, stored["colour"].toInt(), kColours - 1),
                         .folder = stored["folder"].toString(),
                         .sessions = {},
                         .open = static_cast<size_t>(qMax(0, stored["open"].toInt())),
                         .collapsed = stored["collapsed"].toBool()});
    for (const auto& item : stored["terminals"].toArray()) {
      const auto t = item.toObject();
      const auto id = t["id"].toString();
      adopt(projects_.back(), {id.isEmpty() || id.contains('/') ? newId() : id, t["name"].toString(),
                               t["kind"].toString("shell"), t["icon"].toString("shell"), t["command"].toString(),
                               t["folder"].toString(stored["folder"].toString())});
    }
    const auto& sessions = projects_.back().sessions;
    for (const auto& split : stored["splits"].toArray()) {
      std::vector<Panes::Pane> panes;
      for (const auto& item : split.toArray()) {
        const auto pane = item.toObject();
        const auto terminal = size_t(pane["terminal"].toInt(-1)), from = size_t(pane["from"].toInt(-1));
        if (terminal >= sessions.size()) break;
        const auto shares = [&](const Session* session) { return std::any_of(panes.begin(), panes.end(), [&](const auto& p) { return p.session == session; }); };
        auto* session = sessions[terminal].get();
        auto* parent = from < sessions.size() ? sessions[from].get() : nullptr;
        if (shares(session) || splitWith(projects_.back(), session) || (!panes.empty() && !shares(parent))) break;
        panes.push_back({session, panes.empty() ? nullptr : parent, pane["below"].toBool(), qBound(0.1, pane["share"].toDouble(0.5), 0.9)});
      }
      if (panes.size() > 1) projects_.back().splits.emplace_back(std::move(panes));
    }
  }
  window_ = root["window"].toObject();
  project_ = static_cast<size_t>(qMax(0, root["project"].toInt()));
  if (project_ < projects_.size() && root.contains("terminal")) project().open = static_cast<size_t>(qMax(0, root["terminal"].toInt()));

  // Terminals come back only when the settings ask for them, and those left
  // running end otherwise. The rest start when they are opened.
  const auto opens = settings_->opens();
  for (auto& p : projects_) {
    const auto* open = p.open < p.sessions.size() ? p.sessions[p.open].get() : nullptr;
    std::erase_if(p.sessions, [&](const auto& s) {
      if (opens == "terminals") {
        if (!s->reconnect()) s->restoreHistory();
        return false;
      }
      s->end();
      leaveSplit(p, s.get());
      return true;
    });
    const auto found = std::find_if(p.sessions.begin(), p.sessions.end(), [&](const auto& s) { return s.get() == open; });
    p.open = found == p.sessions.end() ? 0 : static_cast<size_t>(found - p.sessions.begin());
  }
  if (opens == "home" || opens == "chosen") {
    std::vector<Project> chosen;
    for (const auto& value : opens == "chosen" ? settings_->startProjects() : QJsonArray()) {
      const auto wanted = value.toObject();
      const auto name = wanted["name"].toString();
      Project project{.name = name, .colour = qBound(0, wanted["colour"].toInt(), kColours - 1), .folder = fullPath(wanted["folder"].toString()), .sessions = {}};
      const auto known = std::find_if(projects_.begin(), projects_.end(), [&](const Project& p) { return p.name == name; });
      if (known != projects_.end()) {
        project.sessions = std::move(known->sessions);
        project.open = known->open;
        project.splits = std::move(known->splits);
        projects_.erase(known);
      }
      chosen.push_back(std::move(project));
    }
    for (auto& p : projects_) {
      if (!p.sessions.empty()) chosen.push_back(std::move(p));
    }
    projects_ = std::move(chosen);
    project_ = 0;
  }
  if (projects_.empty()) {
    projects_.push_back({.name = tr("Home"), .colour = 0, .folder = {}, .sessions = {}});
    project_ = 0;
    return newShell();
  }
  project_ = qMin(project_, projects_.size() - 1);
  show();
}

Panes* Workspace::splitWith(Project& project, const Session* session) {
  const auto found = std::find_if(project.splits.begin(), project.splits.end(), [&](const Panes& panes) { return panes.indexOf(session) >= 0; });
  return found == project.splits.end() ? nullptr : &*found;
}

Session* Workspace::leaveSplit(Project& project, const Session* session) {
  auto* panes = splitWith(project, session);
  auto* heir = panes ? panes->remove(session) : nullptr;
  std::erase_if(project.splits, [](const Panes& split) { return split.all().size() < 2; });
  return heir;
}

Panes Workspace::shownPanes() const {
  if (project_ < projects_.size() && !zoomed_) {
    for (const auto& panes : project().splits) {
      if (panes.indexOf(current()) >= 0) return panes;
    }
  }
  return Panes(current());
}

void Workspace::show() {
  // What a terminal says from here on is about a row that is in the list.
  syncRows();
  const auto panes = shownPanes();
  for (const auto& p : projects_) {
    for (const auto& s : p.sessions) {
      const bool shown = panes.indexOf(s.get()) >= 0;
      s->setCurrent(s.get() == current(), shown);
      if (shown && !s->ended()) s->start();
    }
  }
}

QVariantList Workspace::panes() const {
  QVariantList result;
  const auto shown = shownPanes();
  const auto places = shown.places();
  for (qsizetype i = 0; i < places.size(); ++i) {
    result.append(QVariantMap{{"session", QVariant::fromValue(shown.all()[size_t(i)].session)}, {"place", places[i]}});
  }
  return result;
}

QVariantList Workspace::dividers() const {
  QVariantList result;
  for (const auto& divider : shownPanes().dividers()) {
    result.append(QVariantMap{{"room", divider.room}, {"below", divider.below}, {"share", divider.share}});
  }
  return result;
}

int Workspace::pane() const { return qMax(0, shownPanes().indexOf(current())); }

void Workspace::selectPane(int pane) {
  const auto shown = shownPanes();
  if (pane < 0 || size_t(pane) >= shown.all().size()) return;
  const auto& sessions = project().sessions;
  const auto found = std::find_if(sessions.begin(), sessions.end(), [&](const auto& s) { return s.get() == shown.all()[size_t(pane)].session; });
  if (found != sessions.end() && found->get() != current()) select(project_, size_t(found - sessions.begin()));
}

void Workspace::split(bool below) {
  auto* from = current();
  if (!from) return newShell();
  zoomed_ = false;
  target_ = -1;
  if (!splitWith(project(), from)) project().splits.emplace_back(from);
  const auto next = project().open + 1;
  auto& sessions = project().sessions;
  auto spec = named({.id = {}, .name = tr("Shell"), .kind = "shell", .icon = "shell", .command = {}, .folder = {}});
  spec.folder = from->folder();
  auto* added = adopt(project(), std::move(spec));
  splitWith(project(), from)->split(from, added, below);
  std::rotate(sessions.begin() + ptrdiff_t(next), sessions.end() - 1, sessions.end());
  project().collapsed = false;
  select(project_, next);
  emit opened();
}

void Workspace::moveDivider(int divider, double share) {
  auto* panes = splitWith(project(), current());
  if (!panes || zoomed_) return;
  panes->setShare(divider, share);
  emit currentChanged();
  save_.start();
}

void Workspace::growPane(double by) {
  auto* panes = splitWith(project(), current());
  if (!panes || zoomed_) return;
  panes->grow(current(), by);
  emit currentChanged();
  save_.start();
}

void Workspace::stepPane(const QString& side) {
  zoomed_ = false;
  const auto shown = shownPanes();
  const auto* next = shown.beside(current(), side == "left" ? Panes::Left : side == "right" ? Panes::Right : side == "up" ? Panes::Up : Panes::Down);
  if (next) selectPane(shown.indexOf(next));
  else select(project_, project().open);
}

void Workspace::zoomPane() {
  if (!splitWith(project(), current())) return;
  zoomed_ = !zoomed_;
  select(project_, project().open);
}

void Workspace::setWindow(const QJsonObject& window) {
  if (window_ == window) return;
  window_ = window;
  save_.start();
}

void Workspace::startWithTheseProjects() {
  QJsonArray projects;
  for (const auto& p : projects_) projects.append(QJsonObject{{"name", p.name}, {"colour", p.colour}, {"folder", p.folder}});
  settings_->setStartProjects(projects);
}

// Saved output lasts only as long as the terminals it belongs to, and the
// setting that asks for it.
void Workspace::saveHistory() const {
  QStringList kept;
  if (settings_->opens() == "terminals") {
    for (const auto& p : projects_) {
      for (const auto& s : p.sessions) {
        s->saveHistory();
        kept.append(s->id());
      }
    }
  }
  const QDir directory(Session::historyDirectory());
  for (const auto& name : directory.entryList(QDir::Files | QDir::Hidden)) {
    if (!kept.contains(name)) QFile::remove(directory.filePath(name));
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
      terminals.append(QJsonObject{{"id", spec.id}, {"name", spec.name}, {"kind", spec.kind}, {"icon", spec.icon}, {"command", spec.command}, {"folder", s->folder()}, {"groups", QJsonArray::fromStringList(spec.groups)}});
    }
    const auto numberOf = [&](const Session* session) {
      return int(std::find_if(p.sessions.begin(), p.sessions.end(), [&](const auto& s) { return s.get() == session; }) - p.sessions.begin());
    };
    QJsonArray splits;
    for (const auto& panes : p.splits) {
      QJsonArray split;
      for (const auto& pane : panes.all()) {
        QJsonObject item{{"terminal", numberOf(pane.session)}};
        if (pane.from) {
          item["from"] = numberOf(pane.from);
          item["below"] = pane.below;
          item["share"] = pane.share;
        }
        split.append(item);
      }
      splits.append(split);
    }
    projects.append(QJsonObject{{"name", p.name}, {"colour", p.colour}, {"folder", p.folder}, {"open", int(p.open)}, {"collapsed", p.collapsed}, {"terminals", terminals}, {"splits", splits}});
  }
  QSaveFile file(path());
  if (!file.open(QIODevice::WriteOnly)) return;
  file.write(QJsonDocument(QJsonObject{{"projects", projects}, {"project", int(project_)}, {"window", window_}}).toJson());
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

void Workspace::syncRows() {
  std::vector<Row> wanted;
  for (const auto& p : projects_) {
    wanted.push_back({p.key, nullptr});
    if (p.collapsed) continue;
    for (const auto& s : p.sessions) wanted.push_back({p.key, s.get()});
  }
  // Moving a terminal to another project replaces its row.
  for (int i = int(rows_.size()) - 1; i >= 0; --i) {
    if (std::find(wanted.begin(), wanted.end(), rows_[size_t(i)]) != wanted.end()) continue;
    beginRemoveRows({}, i, i);
    rows_.erase(rows_.begin() + i);
    endRemoveRows();
  }
  for (int i = 0; i < int(wanted.size()); ++i) {
    const auto found = std::find(rows_.begin() + i, rows_.end(), wanted[size_t(i)]);
    const int from = int(found - rows_.begin());
    if (from == i && found != rows_.end()) continue;
    if (found == rows_.end()) {
      beginInsertRows({}, i, i);
      rows_.insert(rows_.begin() + i, wanted[size_t(i)]);
      endInsertRows();
    } else {
      beginMoveRows({}, from, from, {}, i);
      std::rotate(rows_.begin() + i, found, found + 1);
      endMoveRows();
    }
  }
}

void Workspace::changeRows() {
  syncRows();
  emit dataChanged(index(0), index(rowCount() - 1));
  emit currentChanged();
  save_.start();
}

Workspace::Place Workspace::at(int row) const {
  for (size_t p = 0; p < projects_.size() && row >= 0; ++p) {
    if (row == 0) return {p, projects_[p].open};
    --row;
    const auto count = shown(projects_[p]);
    if (row < count) return {p, static_cast<size_t>(row)};
    row -= count;
  }
  return {project_, project().open};
}

int Workspace::rowOf(size_t project) const {
  auto row = static_cast<int>(project);
  for (size_t p = 0; p < project; ++p) row += shown(projects_[p]);
  return row;
}

Session* Workspace::sessionAt(Place place) const {
  if (place.project >= projects_.size() || place.session >= projects_[place.project].sessions.size()) return nullptr;
  return projects_[place.project].sessions[place.session].get();
}

Session* Workspace::current() const { return project_ < projects_.size() ? sessionAt({project_, project().open}) : nullptr; }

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
  const auto* before = current();
  project_ = project;
  const auto count = projects_[project].sessions.size();
  projects_[project].open = count == 0 ? 0 : qMin(session, count - 1);
  if (current() != before) zoomed_ = false;
  show();
  changeRows();
}

void Workspace::aim(int row) { target_ = row < 0 ? -1 : static_cast<int>(at(row).project); }

void Workspace::add(Session::Spec spec) {
  if (target_ >= 0 && target_ < projectCount()) project_ = static_cast<size_t>(target_);
  target_ = -1;
  project().collapsed = false;
  adopt(project(), named(std::move(spec)));
  select(project_, project().sessions.size() - 1);
  emit opened();
}

Session::Spec Workspace::named(Session::Spec spec) const {
  spec.id = newId();
  spec.folder = project().folder;
  // Tell apart terminals that would share a name.
  const auto base = spec.name;
  for (int n = 2; std::any_of(project().sessions.begin(), project().sessions.end(), [&](const auto& s) { return s->name() == spec.name; }); ++n) {
    spec.name = base + " " + QString::number(n);
  }
  return spec;
}

void Workspace::newShell() { add({.id = {}, .name = tr("Shell"), .kind = "shell", .icon = "shell", .command = {}, .folder = {}}); }
void Workspace::openHost(const RemoteHost& host) {
  add({.id = {}, .name = host.name, .kind = "ssh", .icon = "host", .command = host.command, .folder = {}, .groups = host.groups});
}
void Workspace::openTool(const Tool& tool) {
  add({.id = {}, .name = tool.name, .kind = "tool", .icon = tool.icon, .command = tool.command, .folder = {}});
}

QList<std::array<QString, 3>> Workspace::markable() const {
  QList<std::array<QString, 3>> groups, single;
  QHash<QString, int> sizes;
  for (const auto& host : hosts_.all()) {
    single.append({host.command, host.name, host.source});
    for (const auto& group : host.groups) {
      if (!sizes[group]++) groups.append({group, group, {}});
    }
  }
  for (auto& group : groups) group[2] = sizes[group[0]] == 1 ? tr("1 host") : tr("%1 hosts").arg(sizes[group[0]]);
  // Hosts that were typed are in no list.
  for (const auto& project : projects_) {
    for (const auto& session : project.sessions) {
      const auto& spec = session->spec();
      const auto same = [&](const auto& host) { return host[0] == spec.command; };
      if (spec.kind == "ssh" && std::none_of(single.begin(), single.end(), same)) single.append({spec.command, spec.name, tr("Open now")});
    }
  }
  return groups + single;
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
  projects_.push_back({.name = name.trimmed(), .colour = colour, .folder = {}, .sessions = {}});
  project_ = projects_.size() - 1;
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
  const auto path = fullPath(folder.trimmed());
  if (!path.isEmpty() && !QFileInfo(path).isDir()) return emit message(tr("No folder: %1").arg(folder));
  auto& changed = projects_[at(row).project];
  changed.folder = path;
  const auto shown = path.isEmpty() ? QString("~") : path.startsWith(QDir::homePath()) ? "~" + path.mid(QDir::homePath().size()) : path;
  emit message(tr("New terminals in %1 start in %2").arg(changed.name, shown));
  changeRows();
}

void Workspace::toggleProject(int row) {
  auto& toggled = projects_[at(row).project];
  toggled.collapsed = !toggled.collapsed;
  changeRows();
}

void Workspace::moveTerminal(Place from, Place to) {
  auto& source = projects_[from.project];
  auto& target = projects_[to.project];
  const auto* moved = sessionAt(from);
  const bool follow = moved == current();
  if (from.project != to.project) leaveSplit(source, moved);
  const auto* before = sessionAt({from.project, source.open});
  const auto* there = sessionAt({to.project, target.open});
  auto owned = std::move(source.sessions[from.session]);
  source.sessions.erase(source.sessions.begin() + static_cast<ptrdiff_t>(from.session));
  if (from.project == to.project && to.session > from.session) --to.session;
  target.sessions.insert(target.sessions.begin() + static_cast<ptrdiff_t>(to.session), std::move(owned));
  // The terminal that was open in each project still is, unless it left.
  const auto reopen = [](Project& p, const Session* wanted) {
    const auto found = std::find_if(p.sessions.begin(), p.sessions.end(), [&](const auto& s) { return s.get() == wanted; });
    if (found != p.sessions.end()) p.open = static_cast<size_t>(found - p.sessions.begin());
    else p.open = p.sessions.empty() ? 0 : qMin(p.open, p.sessions.size() - 1);
  };
  reopen(source, before);
  reopen(target, follow ? moved : there);
  if (follow) project_ = to.project;
  show();
  changeRows();
}

void Workspace::moveProject(size_t from, size_t to) {
  if (to > from) --to;
  const auto first = projects_.begin();
  if (from < to) std::rotate(first + ptrdiff_t(from), first + ptrdiff_t(from) + 1, first + ptrdiff_t(to) + 1);
  else std::rotate(first + ptrdiff_t(to), first + ptrdiff_t(from), first + ptrdiff_t(from) + 1);
  if (project_ == from) project_ = to;
  else if (from < project_ && project_ <= to) --project_;
  else if (to <= project_ && project_ < from) ++project_;
  changeRows();
}

void Workspace::moveTerminalBy(int by, int row) {
  const auto from = at(row);
  if (!sessionAt(from)) return;
  if (by < 0) {
    if (from.session > 0) moveTerminal(from, {from.project, from.session - 1});
    else if (from.project > 0) moveTerminal(from, {from.project - 1, projects_[from.project - 1].sessions.size()});
  } else if (from.session + 1 < projects_[from.project].sessions.size()) {
    moveTerminal(from, {from.project, from.session + 2});
  } else if (from.project + 1 < projects_.size()) {
    moveTerminal(from, {from.project + 1, 0});
  }
}

void Workspace::moveTerminalTo(int project, int row) {
  const auto from = at(row);
  if (!sessionAt(from) || project < 0 || project >= projectCount() || static_cast<size_t>(project) == from.project) return;
  moveTerminal(from, {static_cast<size_t>(project), projects_[static_cast<size_t>(project)].sessions.size()});
}

void Workspace::moveProjectBy(int by, int row) {
  const auto from = at(row).project;
  if (by < 0 ? from == 0 : from + 1 >= projects_.size()) return;
  moveProject(from, by < 0 ? from - 1 : from + 2);
}

// Where a dragged row belongs when it is let go before row "to". A project goes
// before or after another as a whole, so only the project counts.
Workspace::Place Workspace::landing(int from, int to) const {
  if (index(from).data(KindRole) == "project") {
    size_t p = 0;
    while (p < projects_.size() && 2 * to > rowOf(p) + rowOf(p + 1)) ++p;
    return {p, 0};
  }
  if (to < 1) return {0, 0};
  const auto above = at(to - 1);
  const auto& project = projects_[above.project];
  if (to - 1 == rowOf(above.project)) return {above.project, project.collapsed ? project.sessions.size() : 0};
  return {above.project, above.session + 1};
}

int Workspace::dropRow(int from, int to) const {
  if (from < 0 || from >= rowCount()) return -1;
  const auto place = at(from);
  const auto target = landing(from, to);
  if (index(from).data(KindRole) == "project") {
    return target.project == place.project || target.project == place.project + 1 ? -1 : rowOf(target.project);
  }
  if (target.project == place.project && (target.session == place.session || target.session == place.session + 1)) return -1;
  return qMax(1, to);
}

void Workspace::dragRow(int from, int to) {
  if (dropRow(from, to) < 0) return;
  const auto target = landing(from, to);
  if (index(from).data(KindRole) == "project") moveProject(at(from).project, target.project);
  else moveTerminal(at(from), target);
}

void Workspace::closeTerminal(int row) {
  const auto place = at(row);
  auto* session = sessionAt(place);
  if (!session) return closeProject(row);
  session->close();
  auto& project = projects_[place.project];
  auto& sessions = project.sessions;
  const auto* heir = leaveSplit(project, session);
  const auto* next = place.session == project.open ? heir : sessionAt({place.project, project.open});
  if (session == current()) zoomed_ = false;
  auto owned = std::move(sessions[place.session]);
  sessions.erase(sessions.begin() + static_cast<ptrdiff_t>(place.session));
  owned.release()->deleteLater();
  const auto found = std::find_if(sessions.begin(), sessions.end(), [&](const auto& s) { return s.get() == next; });
  if (found != sessions.end()) project.open = static_cast<size_t>(found - sessions.begin());
  else if (project.open >= sessions.size()) project.open = sessions.empty() ? 0 : sessions.size() - 1;
  if (place.project == project_) return select(project_, project.open);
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
  select(project_, project().open);
}

void Workspace::step(int by) {
  const auto count = static_cast<int>(project().sessions.size());
  if (count) select(project_, static_cast<size_t>((static_cast<int>(project().open) + by + count) % count));
}

void Workspace::stepProject(int by) {
  const auto count = static_cast<int>(projects_.size());
  selectProject((static_cast<int>(project_) + by + count) % count + 1);
}

void Workspace::selectProject(int number) {
  if (number >= 1 && number <= projectCount()) select(static_cast<size_t>(number - 1), projects_[static_cast<size_t>(number - 1)].open);
}

void Workspace::selectTerminal(int number) {
  if (number >= 1 && static_cast<size_t>(number) <= project().sessions.size()) select(project_, static_cast<size_t>(number - 1));
}

void Workspace::selectRow(int row) {
  const auto place = at(row);
  select(place.project, place.session);
}

int Workspace::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }

QVariant Workspace::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= rowCount()) return {};
  const auto [key, shownSession] = rows_[static_cast<size_t>(index.row())];
  const auto it = std::find_if(projects_.begin(), projects_.end(), [&](const Project& p) { return p.key == key; });
  if (it == projects_.end()) return {};
  const auto& project = *it;
  const bool open = it - projects_.begin() == static_cast<ptrdiff_t>(project_);
  if (role == ColourRole) return project.colour;
  if (!shownSession) {
    switch (role) {
      case KindRole: return "project";
      case NameRole: return project.name;
      case CountRole: return static_cast<int>(project.sessions.size());
      case CurrentRole: return open && shown(project) == 0;
      case CollapsedRole: return project.collapsed;
      case StateRole: {
        if (!project.collapsed) return QString();
        QStringList states;
        for (const auto& s : project.sessions) states.append(s->state());
        for (const auto& state : {Session::tr("Waiting"), Session::tr("Bell"), Session::tr("Done")}) {
          if (states.contains(state)) return state;
        }
        return QString();
      }
      case IconRole: return QString();
      case NumberRole: return 0;
      default: return {};
    }
  }
  const auto found = std::find_if(project.sessions.begin(), project.sessions.end(), [&](const auto& s) { return s.get() == shownSession; });
  if (found == project.sessions.end()) return {};
  const auto number = static_cast<size_t>(found - project.sessions.begin());
  switch (role) {
    case KindRole: return "terminal";
    case NameRole: return (*found)->name();
    case IconRole: return (*found)->icon();
    case StateRole: return (*found)->state();
    case CountRole: return 0;
    case CollapsedRole: return false;
    case NumberRole: return static_cast<int>(number) + 1;
    case CurrentRole: return open && number == project.open;
    default: return {};
  }
}

QHash<int, QByteArray> Workspace::roleNames() const {
  return {{KindRole, "kind"},   {NameRole, "name"},   {ColourRole, "colour"}, {IconRole, "icon"},
          {StateRole, "state"}, {CountRole, "count"}, {CurrentRole, "current"}, {NumberRole, "number"},
          {CollapsedRole, "collapsed"}};
}

void Workspace::refreshHosts() { hosts_.refresh(settings_->hostSources()); }

void Workspace::findTools() {
  const auto shell = userShell();
  QStringList checks;
  for (const auto& tool : kKnownTools) {
    // Another program called goose looks after databases.
    const auto check = tool.icon == "goose" ? "goose session --help 2>&1 | grep -qi session" : "command -v " + tool.command + " >/dev/null 2>&1";
    checks.append(check + " && echo 'hord-tool:" + tool.command + "'");
  }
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
