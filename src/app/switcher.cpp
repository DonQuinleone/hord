#include "app/switcher.h"

#include <algorithm>

#include <QDesktopServices>
#include <QRegularExpression>
#include <QUrl>

static const QString kTick = QStringLiteral("✓");

QString lineCount(int lines) {
  return lines == 1 ? Switcher::tr("1 line") : Switcher::tr("%1 lines").arg(lines);
}

Switcher::Switcher(Workspace* workspace, Settings* settings, QObject* parent)
    : QAbstractListModel(parent), workspace_(workspace), settings_(settings) {
  connect(&workspace->hosts(), &HostList::changed, this, &Switcher::refresh);
}

void Switcher::open(const QString& choice, const QVariantList& commands) {
  choice_ = choice;
  commands_ = commands;
  shown_ = settings_->colourTheme().name;
  query_.clear();
  emit choiceChanged();
  emit queryChanged();
  rebuild();
  const auto chosen = std::find_if(items_.rbegin(), items_.rend(), [](const Item& item) { return item.meta == kTick; });
  setCurrent(chosen == items_.rend() ? 0 : int(items_.rend() - chosen) - 1);
}

void Switcher::close() { settings_->previewTheme({}); }

void Switcher::setQuery(const QString& query) {
  if (query == query_) return;
  query_ = query;
  emit queryChanged();
  rebuild();
  setCurrent(0);
}

// Hosts can arrive while the box is open. Return must still open the row that
// was highlighted.
void Switcher::refresh() {
  const auto chosen = items_.value(current_);
  rebuild();
  const auto same = std::find_if(items_.begin(), items_.end(), [&](const Item& item) {
    return item.section == chosen.section && item.name == chosen.name;
  });
  setCurrent(same == items_.end() ? 0 : int(same - items_.begin()));
}

void Switcher::setCurrent(int row) {
  current_ = std::clamp(row, 0, std::max(0, int(items_.size()) - 1));
  settings_->previewTheme(items_.isEmpty() ? QString() : items_[current_].theme);
  emit currentChanged();
}

void Switcher::step(int by) {
  const int count = int(items_.size());
  if (std::abs(by) == 1 && count > 0) setCurrent((current_ + by + count) % count);
  else setCurrent(current_ + by);
}

void Switcher::gather(const std::function<void(Item)>& add) {
  const auto tick = [](bool on) { return on ? kTick : QString(); };
  if (choice_ == "commands") {
    for (qsizetype i = commands_.size(); i-- > 0;) {
      const auto entry = commands_[i].toMap();
      add({{}, entry["text"].toString(), {}, lineCount(entry["lines"].toInt()), -1, [=, this] { emit command(int(i)); }});
    }
    return;
  }
  if (choice_ == "links") {
    for (const auto& address : commands_) add({{}, address.toString(), {}, {}, -1, [address] { QDesktopServices::openUrl(QUrl(address.toString())); }});
    return;
  }
  if (choice_ == "paste") {
    const int lines = int(commands_.value(0).toString().trimmed().count('\n')) + 1;
    add({{}, tr("Paste %1").arg(lineCount(lines)), {}, {}, -1, [this] { emit action("paste-anyway"); }});
    add({{}, tr("Cancel"), {}, {}, -1, [] {}});
    return;
  }
  if (choice_ == "theme" || choice_ == "dark-theme" || choice_ == "light-theme") {
    if (choice_ == "theme") add({{}, tr("Follow the system"), {}, tick(settings_->theme() == "system"), -1, [this] { settings_->setTheme("system"); }});
    for (const bool dark : {true, false}) {
      if (choice_ == (dark ? "light-theme" : "dark-theme")) continue;
      for (const auto& theme : Theme::all()) {
        if (theme.terminal.dark != dark) continue;
        const bool chosen = choice_ == "theme" ? theme.name == shown_ : theme.name == (dark ? settings_->darkTheme() : settings_->lightTheme());
        add({dark ? tr("Dark") : tr("Light"), theme.name, {}, tick(chosen), -1, [=, this] {
          if (choice_ == "theme") settings_->chooseTheme(theme.name);
          else settings_->setThemeFor(dark, theme.name);
        }, theme.name});
      }
    }
    return;
  }
  if (choice_ == "keymap") {
    for (const auto& [id, label] : {std::pair<QString, QString>{"standard", tr("Standard")}, {"vim", "Vim"}, {"emacs", "Emacs"}, {"tmux", "tmux"}}) {
      add({{}, label, {}, tick(settings_->keymapName() == id), -1, [=, this] { settings_->setKeymapName(id); }});
    }
    return;
  }
  if (choice_ == "font") {
    for (const auto& family : Settings::fonts()) {
      add({{}, family, {}, tick(settings_->font() == family), -1, [=, this] { settings_->setFont(family); }});
    }
    return;
  }
  if (choice_ == "hosts") {
    for (const auto& host : workspace_->hosts().all()) {
      add({{}, host.name, "host", host.source, -1, [=, this] { workspace_->openHost(host); }});
    }
    // A host that is in no list can be typed in full.
    if (const auto host = hosts::typed(query_)) {
      add({{}, tr("Connect to %1").arg(query_.trimmed()), "host", {}, -1, [=, this] { workspace_->openHost(*host); }});
    }
    return;
  }
  if (choice_ == "marked-hosts") {
    const auto marked = settings_->markedHosts();
    for (const auto& [id, name, about] : workspace_->markable()) {
      if (!marked.contains(id)) add({{}, name, {}, about, -1, [=, this] { settings_->setHostMarked(id, true); }});
    }
    return;
  }
  if (choice_ == "keep-running") {
    // Kept terminals are only worth anything when they come back.
    add({{}, tr("Keep running after Hord closes"), {}, tick(settings_->keepRunning()), -1, [this] {
      settings_->setOpens("terminals");
      settings_->setKeepRunning(true);
    }});
    add({{}, tr("End when Hord closes"), {}, tick(!settings_->keepRunning()), -1, [this] { settings_->setKeepRunning(false); }});
    return;
  }
  if (choice_ == "move-terminal") {
    const auto& projects = workspace_->projects();
    for (size_t p = 0; p < projects.size(); ++p) {
      add({{}, projects[p].name, {}, tick(workspace_->projectAt(row_) == int(p)), projects[p].colour, [=, this] { workspace_->moveTerminalTo(int(p), row_); }});
    }
    return;
  }
  if (choice_ == "project-colour") {
    const auto names = Workspace::colourNames();
    for (int i = 0; i < names.size(); ++i) {
      add({{}, names[i], {}, tick(workspace_->projectColour() == i), i, [=, this] { workspace_->setProjectColour(i); }});
    }
    return;
  }

  const auto& projects = workspace_->projects();
  for (size_t p = 0; p < projects.size(); ++p) {
    for (size_t s = 0; s < projects[p].sessions.size(); ++s) {
      const auto& session = *projects[p].sessions[s];
      const auto meta = session.state().isEmpty() ? projects[p].name : session.state() + " · " + projects[p].name;
      add({tr("Open"), session.name(), session.icon(), meta, projects[p].colour, [=, this] { workspace_->select(p, s); }});
    }
  }
  for (const auto& host : workspace_->hosts().all()) {
    add({tr("Hosts"), host.name, "host", host.source, -1, [=, this] { workspace_->openHost(host); }});
  }
  const auto section = tr("New terminal in %1").arg(workspace_->projectName());
  add({section, tr("Terminal"), "shell", settings_->keymap().shortcut("new-shell"), -1, [this] { workspace_->newShell(); }});
  for (const auto& tool : workspace_->tools()) {
    add({section, tool.name, tool.icon, {}, -1, [=, this] { workspace_->openTool(tool); }});
  }
  for (const auto& name : settings_->macroNames()) {
    add({tr("Macros"), name, "macro", settings_->keymap().shortcut(kMacroPrefix + name), -1, [=, this] { emit action(kMacroPrefix + name); }});
  }
  static const QRegularExpression numbered("^(terminal|project)-\\d$");
  for (const auto& entry : Keymap::actions()) {
    const QString id = entry.id;
    if (id == "search" || id == "new-shell" || id == "extend" || id == "send-prefix" || numbered.match(id).hasMatch()) continue;
    add({tr("Actions"), tr(entry.label), {}, settings_->keymap().shortcut(id), -1, [=, this] { emit action(id); }});
  }
}

void Switcher::rebuild() {
  const auto words = query_.toLower().split(' ', Qt::SkipEmptyParts);
  QList<Item> next;
  gather([&](Item item) {
    const auto text = (item.name + ' ' + item.meta + ' ' + item.section).toLower();
    if (std::all_of(words.begin(), words.end(), [&](const QString& word) { return text.contains(word); })) next.append(std::move(item));
  });
  // Within a section, names that start with the query come first.
  if (!words.isEmpty()) {
    for (auto begin = next.begin(); begin != next.end();) {
      const auto end = std::find_if(begin, next.end(), [&](const Item& i) { return i.section != begin->section; });
      std::stable_partition(begin, end, [&](const Item& i) { return i.name.startsWith(words[0], Qt::CaseInsensitive); });
      begin = end;
    }
  }
  beginResetModel();
  items_ = std::move(next);
  endResetModel();
}

void Switcher::activate(int row) {
  if (row < 0 || row >= items_.size()) return;
  const auto run = items_[row].run;
  run();
}

int Switcher::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(items_.size()); }

QVariant Switcher::data(const QModelIndex& index, int role) const {
  if (index.row() < 0 || index.row() >= items_.size()) return {};
  const auto& item = items_[index.row()];
  switch (role) {
    case SectionRole: return item.section;
    case NameRole: return item.name;
    case IconRole: return item.icon;
    case MetaRole: return item.meta;
    case ColourRole: return item.colour;
    default: return {};
  }
}

QHash<int, QByteArray> Switcher::roleNames() const {
  return {{SectionRole, "section"}, {NameRole, "name"}, {IconRole, "icon"}, {MetaRole, "meta"}, {ColourRole, "colour"}};
}
