#include "app/preferences.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QKeySequence>
#include <QUrl>

#include "app/localmodel.h"
#include "app/settings.h"
#include "app/workspace.h"

namespace {

// What can become of a macro's output, as the settings file names it.
QList<std::pair<QString, QString>> outcomes() {
  return {{"copy", Preferences::tr("Copy output")},
          {"secret", Preferences::tr("Copy output as a secret")},
          {"type", Preferences::tr("Type output")},
          {"here", Preferences::tr("Run in this terminal")},
          {"open", Preferences::tr("Run in a new terminal")}};
}

// The ways to close, with the keys themselves in their names.
QList<Preferences::Option> closings(const Settings* settings, const char* action) {
  const auto shortcut = settings->menuShortcut(action);
  const auto keys = shortcut.isEmpty() ? Preferences::tr("the shortcut") : QKeySequence(shortcut).toString(QKeySequence::NativeText);
  return {{"press", Preferences::tr("Press %1").arg(keys)},
          {"double", Preferences::tr("Double press %1").arg(keys)},
          {"hold", Preferences::tr("Hold %1").arg(keys)}};
}

}  // namespace

Preferences::Preferences(Settings* settings, Workspace* workspace, QObject* parent) : QObject(parent), settings_(settings) {
  connect(settings, &Settings::changed, this, &Preferences::changed);
  connect(settings, &Settings::keysChanged, this, &Preferences::changed);
  connect(settings->localModel(), &LocalModel::changed, this, &Preferences::changed);
  connect(workspace, &Workspace::toolsChanged, this, &Preferences::changed);
  connect(workspace, &Workspace::hostsChanged, this, &Preferences::changed);

  const auto theme = [=](const QString& id, const QString& title, bool dark) {
    return Item{
        .id = id,
        .title = title,
        .kind = Picker,
        .tab = "theme",
        .get = [=] { return dark ? settings->darkTheme() : settings->lightTheme(); },
        .set = [=](const QVariant& value) { settings->setThemeFor(dark, value.toString()); },
        .options =
            [=] {
              QList<Option> result;
              for (const auto& theme : Theme::all()) {
                if (theme.terminal.dark == dark) result.append({theme.name, theme.name});
              }
              return result;
            },
    };
  };
  const auto options = [](QList<Option> list) { return [=] { return list; }; };
  auto* local = settings->localModel();

  pages_ = {
      {"general",
       tr("General"),
       {
           {.id = "opens",
            .title = tr("When Hord launches"),
            .kind = Choice,
            .get = [=] { return settings->opens(); },
            .set = [=](const QVariant& value) { settings->setOpens(value.toString()); },
            .options = options({{"home", tr("New session")}, {"projects", tr("Restore projects")}, {"terminals", tr("Restore projects and terminals")}})},
           {.id = "window",
            .title = tr("Default window position"),
            .kind = Choice,
            .get = [=] { return settings->window(); },
            .set = [=](const QVariant& value) { settings->setWindow(value.toString()); },
            .options = options({{"last", tr("From previous session")}, {"maximised", tr("Maximised")}, {"full-screen", tr("Full screen")}})},
           {.id = "keep-running",
            .title = tr("When Hord closes"),
            .kind = Choice,
            .get = [=] { return settings->keepRunning() ? "keep" : "end"; },
            .set = [=](const QVariant& value) { settings->setKeepRunning(value == "keep"); },
            .options = options({{"end", tr("Close terminals")}, {"keep", tr("Keep terminals running in background")}}),
            .applies = [=] { return settings->opens() == "terminals"; }},
           {.id = "close-terminal",
            .title = tr("To close a terminal"),
            .kind = Choice,
            .get = [=] { return settings->closeTerminal(); },
            .set = [=](const QVariant& value) { settings->setCloseTerminal(value.toString()); },
            .options = [=] { return closings(settings, "close-terminal"); }},
           {.id = "close-hord",
            .title = tr("To close Hord"),
            .kind = Choice,
            .get = [=] { return settings->closeHord(); },
            .set = [=](const QVariant& value) { settings->setCloseHord(value.toString()); },
            .options = [=] { return closings(settings, "quit"); }},
           {.id = "settings-file",
            .title = tr("Open Settings File"),
            .kind = Button,
            .set = [=](const QVariant&) { QDesktopServices::openUrl(QUrl::fromLocalFile(settings->path())); }},
       }},
      {"appearance",
       tr("Appearance"),
       {
           {.id = "theme",
            .title = tr("Appearance"),
            .kind = Looks,
            .get = [=] { return settings->theme(); },
            .set = [=](const QVariant& value) { settings->setTheme(value.toString()); },
            .options = options({{"light", tr("Light")}, {"dark", tr("Dark")}, {"system", tr("Follow system")}})},
           theme("light-theme", tr("Light theme"), false),
           theme("dark-theme", tr("Dark theme"), true),
           {.id = "font",
            .title = tr("Font"),
            .kind = Picker,
            .get = [=] { return settings->font(); },
            .set = [=](const QVariant& value) { settings->setFont(value.toString()); },
            .options =
                [] {
                  QList<Option> result;
                  for (const auto& family : Settings::fonts()) result.append({family, family});
                  return result;
                }},
           {.id = "font-size",
            .title = tr("Text size"),
            .kind = Number,
            .beside = true,
            .get = [=] { return settings->fontSize(); },
            .set = [=](const QVariant& value) { settings->setFontSize(value.toDouble()); },
            .least = Settings::kSmallestText,
            .most = Settings::kLargestText},
           {.id = "transparency",
            .title = tr("Transparency (%)"),
            .kind = Number,
            .get = [=] { return settings->transparency(); },
            .set = [=](const QVariant& value) { settings->setTransparency(value.toInt()); },
            .least = 0,
            .most = Settings::kClearest,
            .step = 5},
#ifdef Q_OS_MACOS
           {.id = "blur",
            .title = tr("Blur what is behind the window"),
            .kind = Switch,
            .get = [=] { return settings->blur(); },
            .set = [=](const QVariant& value) { settings->setBlur(value.toBool()); },
            .applies = [=] { return settings->transparency() > 0; }},
#endif
           {.id = "animations",
            .title = tr("Animations"),
            .kind = Switch,
            .get = [=] { return settings->animations(); },
            .set = [=](const QVariant& value) { settings->setAnimations(value.toBool()); }},
#ifndef Q_OS_MACOS
           {.id = "show-menu-bar",
            .title = tr("Show the menu bar"),
            .kind = Switch,
            .get = [=] { return settings->showMenuBar(); },
            .set = [=](const QVariant& value) { settings->setShowMenuBar(value.toBool()); }},
#endif
           {.id = "cursor",
            .title = tr("Cursor"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursor(); },
            .set = [=](const QVariant& value) { settings->setCursor(value.toString()); },
            .options = options({{"block", tr("Block")}, {"bar", tr("Bar")}, {"underline", tr("Underline")}, {"outline", tr("Outline")}})},
           {.id = "cursor-colour",
            .title = tr("Cursor colour"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursorColour(); },
            .set = [=](const QVariant& value) { settings->setCursorColour(value.toString()); },
            .options =
                [=] {
                  QList<Option> result = {{"theme", tr("From the theme")}};
                  const auto names = Workspace::colourNames();
                  for (qsizetype i = 0; i < names.size(); ++i) result.append({Settings::projectColourIds().value(i), names[i]});
                  // One set by hand in settings.json.
                  if (settings->cursorColour().startsWith('#')) result.append({settings->cursorColour(), tr("Custom")});
                  return result;
                }},
           {.id = "cursor-blink",
            .title = tr("Animate the cursor"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursorBlink(); },
            .set = [=](const QVariant& value) { settings->setCursorBlink(value.toString()); },
            .options = options({{"program", tr("When a program asks")}, {"on", tr("Always")}, {"off", tr("Never")}})},
           {.id = "cursor-animation",
            .title = tr("Cursor animation"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursorAnimation(); },
            .set = [=](const QVariant& value) { settings->setCursorAnimation(value.toString()); },
            .options = options({{"blink", tr("Blink")}, {"fade", tr("Fade")}, {"pulse", tr("Pulse")}, {"glow", tr("Glow")}}),
            .applies = [=] { return settings->cursorBlink() != "off"; }},
           {.id = "cursor-trail",
            .title = tr("Cursor trail"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursorTrail(); },
            .set = [=](const QVariant& value) { settings->setCursorTrail(value.toString()); },
            .options = options({{"off", tr("None")}, {"smear", tr("Smear")}, {"comet", tr("Comet")}, {"sparks", tr("Sparks")}, {"echo", tr("Echo")}, {"ripple", tr("Ripple")}})},
           {.id = "cursor-trail-length",
            .title = tr("Trail length"),
            .kind = Choice,
            .tab = "cursor",
            .get = [=] { return settings->cursorTrailLength(); },
            .set = [=](const QVariant& value) { settings->setCursorTrailLength(value.toString()); },
            .options = options({{"short", tr("Short")}, {"long", tr("Long")}}),
            .applies = [=] { return settings->cursorTrail() != "off"; }},
           {.id = "project-list",
            .title = tr("Project list"),
            .kind = Choice,
            .tab = "project-list",
            .get = [=] { return !settings->showProjects() ? "hidden" : settings->compactProjects() ? "compact" : "full"; },
            .set =
                [=](const QVariant& value) {
                  settings->setShowProjects(value != "hidden");
                  if (value != "hidden") settings->setCompactProjects(value == "compact");
                },
            .options = options({{"full", tr("Full")}, {"compact", tr("Compact")}, {"hidden", tr("Hidden")}})},
           {.id = "project-width",
            .title = tr("Width"),
            .kind = Number,
            .tab = "project-list",
            .get = [=] { return settings->projectWidth(); },
            .set = [=](const QVariant& value) { settings->setProjectWidth(value.toDouble()); },
            .least = Settings::kNarrowestList,
            .most = Settings::kWidestList,
            .applies = [=] { return settings->showProjects() && !settings->compactProjects(); }},
           {.id = "show-status-bar",
            .title = tr("Show the status bar"),
            .kind = Switch,
            .tab = "status-bar",
            .get = [=] { return settings->showStatusBar(); },
            .set = [=](const QVariant& value) { settings->setShowStatusBar(value.toBool()); }},
           {.id = "status-parts",
            .title = tr("From left to right"),
            .kind = List,
            .tab = "status-bar",
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& part : settings->statusParts()) result.append({part.label(), part.command});
                  return result;
                },
            .ways =
                [=] {
                  const auto parts = settings->statusParts();
                  QList<Way> result;
                  for (const auto& id : {"terminal", "branch", "folder", "host", "result", "time", "hints", "space"}) {
                    if (const StatusPart part{id}; part.id == "space" || !parts.contains(part)) result.append({id, part.label()});
                  }
                  result.append({"command", tr("Command"), {{tr("Name")}, {tr("Command that prints one line")}}});
                  return result;
                },
            .add = [=](const QStringList& values) { return settings->addStatusPart({values.value(0), values.value(1), values.value(2)}); },
            .remove = [=](int row) { settings->removeStatusPart(row); },
            .move = [=](int from, int to) { settings->moveStatusPart(from, to); },
            .applies = [=] { return settings->showStatusBar(); }},
       },
       {{"theme", tr("Theme")}, {"cursor", tr("Cursor")}, {"project-list", tr("Project list")}, {"status-bar", tr("Status bar")}},
       true},
      {"behaviour",
       tr("Behaviour"),
       {
           {.id = "mark-commands",
            .title = tr("Mark commands in bash, zsh and fish"),
            .kind = Switch,
            .get = [=] { return settings->markCommands(); },
            .set = [=](const QVariant& value) { settings->setMarkCommands(value.toBool()); }},
           {.id = "newest-first",
            .title = tr("Show the newest command at the top"),
            .kind = Switch,
            .get = [=] { return settings->newestFirst(); },
            .set = [=](const QVariant& value) { settings->setNewestFirst(value.toBool()); }},
#ifdef Q_OS_MACOS
           {.id = "option-as-alt",
            .title = tr("Option key as Alt"),
            .kind = Choice,
            .get = [=] { return settings->optionAsAlt(); },
            .set = [=](const QVariant& value) { settings->setOptionAsAlt(value.toString()); },
            .options = options({{"none", tr("Neither")}, {"left", tr("Left")}, {"right", tr("Right")}, {"both", tr("Both")}})},
#endif
       }},
      {"keyboard",
       tr("Keyboard"),
       {
           {.id = "keymap",
            .title = tr("Shortcut set"),
            .kind = Choice,
            .get = [=] { return settings->keymapName(); },
            .set = [=](const QVariant& value) { settings->setKeymapName(value.toString()); },
            .options = options({{"standard", tr("Standard")}, {"vim", "Vim"}, {"emacs", "Emacs"}, {"tmux", "tmux"}})},
           {.id = "shortcuts", .title = tr("Shortcuts"), .kind = Shortcuts},
       }},
      {"redaction",
       tr("Redaction"),
       {
           {.id = "redact",
            .title = tr("Hide secrets in what is copied"),
            .kind = Switch,
            .get = [=] { return settings->redact(); },
            .set = [=](const QVariant& value) { settings->setRedact(value.toBool()); }},
           {.id = "redact-with",
            .title = tr("Look for secrets with"),
            .kind = Choice,
            .get = [=] { return settings->redactWith(); },
            .set = [=](const QVariant& value) { settings->setRedactWith(value.toString()); },
            .options = options({{"patterns", tr("Rules only")}, {"model", tr("Rules and a local model")}}),
            .applies = [=] { return settings->redact(); }},
           {.id = "redact-model",
            .title = tr("Local model"),
            .kind = Choice,
            .get = [=] { return local->chosen().isEmpty() ? settings->redactModel() : local->chosen(); },
            .set = [=](const QVariant& value) { settings->setRedactModel(value.toString()); },
            .options =
                [=] {
                  QList<Option> result;
                  for (const auto& offer : LocalModel::offers()) {
                    auto label = tr("%1, %2 GB").arg(offer.name, QString::number(double(offer.size) / 1e9, 'f', 1));
                    if (offer.id == LocalModel::recommended()) label += " " + tr("(recommended)");
                    if (local->downloading() == offer.id) label += ", " + tr("downloading %1%").arg(local->progress());
                    else if (local->downloaded(offer.id)) label += ", " + tr("downloaded");
                    result.append({offer.id, label});
                  }
                  result.append({"ollama", tr("Ollama's smallest, when it is running")});
                  // One named by hand in settings.json.
                  if (const auto name = settings->redactModel(); local->chosen().isEmpty() && name != "ollama") result.append({name, tr("Ollama's %1").arg(name)});
                  return result;
                },
            .applies = [=] { return settings->redact() && settings->redactWith() == "model"; }},
           {.id = "download-model",
            .title = tr("Download Model"),
            .kind = Button,
            .set = [=](const QVariant&) { local->download(local->chosen()); },
            .applies =
                [=] {
                  return settings->redact() && settings->redactWith() == "model" && !local->chosen().isEmpty() && !local->downloaded(local->chosen()) &&
                         local->downloading().isEmpty();
                }},
           {.id = "cancel-download",
            .title = tr("Cancel Download"),
            .kind = Button,
            .set = [=](const QVariant&) { local->cancel(); },
            .applies = [=] { return !local->downloading().isEmpty(); }},
           {.id = "remove-model",
            .title = tr("Remove Model"),
            .kind = Button,
            .set = [=](const QVariant&) { local->remove(local->chosen()); },
            .applies =
                [=] {
                  return settings->redact() && settings->redactWith() == "model" && local->downloaded(local->chosen()) && local->downloading().isEmpty();
                }},
           {.id = "redact-rules",
            .title = tr("Rules"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& rule : settings->redactRules()) {
                    const auto kind = rule.kind == "glob" ? tr("Glob") : tr("Regular expression");
                    result.append({.name = rule.name, .detail = kind + " · " + rule.pattern, .values = {rule.kind, rule.name, rule.pattern}, .on = rule.enabled});
                  }
                  return result;
                },
            .ways =
                [=] {
                  return QList<Way>{{"glob", tr("Glob"), {{tr("Name")}, {tr("Pattern, such as *@example.com")}}},
                                    {"regex", tr("Regular expression"), {{tr("Name")}, {tr("Pattern")}}}};
                },
            .add = [=](const QStringList& values) { return settings->addRedactRule({values.value(1), values.value(0), values.value(2)}); },
            .remove = [=](int row) { settings->removeRedactRule(row); },
            .change =
                [=](int row, const QStringList& values) {
                  return settings->changeRedactRule(row, {values.value(1), values.value(0), values.value(2), settings->redactRules().value(row).enabled});
                },
            .enable =
                [=](int row, bool on) {
                  auto rule = settings->redactRules().value(row);
                  rule.enabled = on;
                  settings->changeRedactRule(row, rule);
                },
            .applies = [=] { return settings->redact(); }},
           {.id = "restore-rules",
            .title = tr("Restore Stock Rules"),
            .kind = Button,
            .set = [=](const QVariant&) { settings->restoreRedactRules(); },
            .applies = [=] { return settings->redact(); }},
           {.id = "rules-file",
            .title = tr("Open Rules File"),
            .kind = Button,
            .set =
                [=](const QVariant&) {
                  settings->keepRedactRules();
                  QDesktopServices::openUrl(QUrl::fromLocalFile(settings->rulesPath()));
                },
            .applies = [=] { return settings->redact(); }},
       }},
      {"hosts",
       tr("Remotes"),
       {
           {.id = "hosts",
            .title = tr("Read remotes from"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  const auto sources = settings->hostSources();
                  for (int i = 0; i < sources.size(); ++i) result.append({sources[i].label(), workspace->hostStatus().value(i)});
                  return result;
                },
            .ways =
                [=] {
                  const auto sources = settings->hostSources();
                  QList<Way> result;
                  for (const auto& id : {"ssh-config", "known-hosts", "tailscale", "netbird", "coder"}) {
                    if (const HostSource source{id, {}, {}, {}}; !sources.contains(source)) result.append({id, source.label()});
                  }
                  result.append({"ansible", tr("Ansible inventory"), {{tr("Folder or inventory file")}}, true});
                  result.append({"terraform", tr("Terraform or OpenTofu"), {{tr("Folder or state file")}}, true});
                  result.append({"command", tr("Command"), {{tr("Name")}, {tr("Command that lists hosts")}}});
                  return result;
                },
            .add =
                [=](const QStringList& values) {
                  const auto from = values.value(0);
                  const bool command = from == "command";
                  return settings->addHostSource({from, command ? QString() : values.value(1), command ? values.value(1) : QString(), values.value(2)});
                },
            .remove = [=](int row) { settings->removeHostSource(row); }},
           {.id = "refresh-hosts", .title = tr("Refresh Remotes"), .kind = Button, .set = [=](const QVariant&) { workspace->refreshHosts(); }},
           {.id = "marked-hosts",
            .title = tr("Mark commands on"),
            .kind = List,
            .set = [=](const QVariant& host) { settings->setHostMarked(host.toString(), true); },
            .options =
                [=] {
                  QList<Option> result;
                  const auto marked = settings->markedHosts();
                  for (const auto& [id, name, about] : workspace->markable()) {
                    if (!marked.contains(id)) result.append({id, about.isEmpty() ? name : name + ", " + about});
                  }
                  return result;
                },
            .rows =
                [=] {
                  const auto known = workspace->markable();
                  QList<Row> result;
                  for (const auto& id : settings->markedHosts()) {
                    const auto it = std::find_if(known.begin(), known.end(), [&](const auto& host) { return host[0] == id; });
                    result.append(it == known.end() ? Row{id, {}} : Row{(*it)[1], (*it)[2]});
                  }
                  return result;
                },
            .remove = [=](int row) { settings->setHostMarked(settings->markedHosts().value(row), false); }},
       }},
      {"tools",
       tr("AI Tools"),
       {
           {.id = "tool",
            .title = tr("Preferred tool"),
            .kind = Choice,
            .get =
                [=] {
                  const auto names = workspace->toolNames();
                  return names.contains(settings->tool()) ? settings->tool() : names.value(0);
                },
            .set = [=](const QVariant& value) { settings->setTool(value.toString()); },
            .options =
                [=] {
                  QList<Option> result;
                  for (const auto& tool : workspace->tools()) result.append({tool.name, tool.name, tool.icon});
                  return result;
                }},
           {.id = "found-tools",
            .title = tr("Found on this computer"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& tool : workspace->foundTools()) result.append({tool.name, tool.command, tool.icon});
                  return result;
                }},
           {.id = "own-tools",
            .title = tr("Your own"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& tool : workspace->ownTools()) result.append({tool.name, tool.command, tool.icon});
                  return result;
                },
            .fields = {{tr("Name")}, {tr("Command")}},
            .add = [=](const QStringList& values) { return settings->addTool(values.value(0), values.value(1)); },
            .remove = [=](int row) { settings->removeTool(row); }},
       }},
      {"macros",
       tr("Macros"),
       {
           {.id = "macros",
            .title = tr("Macros"),
            .kind = List,
            .rows =
                [=] {
                  const auto names = outcomes();
                  QList<Row> result;
                  for (const auto& macro : settings->macros()) {
                    const auto it = std::find_if(names.begin(), names.end(), [&](const auto& name) { return name.first == macro.then; });
                    result.append({macro.name, (it == names.end() ? macro.then : it->second) + " · " + macro.command, "macro"});
                  }
                  return result;
                },
            .ways =
                [=] {
                  QList<Way> result;
                  for (const auto& [id, title] : outcomes()) result.append({id, title, {{tr("Name")}, {tr("Command")}}});
                  return result;
                },
            .add = [=](const QStringList& values) { return settings->addMacro({values.value(1), values.value(2), values.value(0)}); },
            .remove = [=](int row) { settings->removeMacro(row); }},
       }},
  };
}

QVariantList Preferences::described() const {
  QVariantList result;
  for (const auto& page : pages_) {
    QVariantList items;
    for (const auto& item : page.items) {
      QStringList fields;
      for (const auto& field : item.fields) fields.append(field.title);
      items.append(QVariantMap{{"id", item.id}, {"title", item.title}, {"kind", item.kind}, {"tab", item.tab}, {"beside", item.beside}, {"least", item.least}, {"most", item.most}, {"step", item.step}, {"fields", fields}, {"chooses", bool(item.options)}, {"removes", bool(item.remove)}, {"moves", bool(item.move)}, {"changes", bool(item.change)}, {"enables", bool(item.enable)}});
    }
    QVariantList tabs;
    for (const auto& tab : page.tabs) tabs.append(QVariantMap{{"id", tab.value}, {"title", tab.label}});
    result.append(QVariantMap{{"id", page.id}, {"title", page.title}, {"items", items}, {"tabs", tabs}, {"preview", page.preview}});
  }
  return result;
}

const Preferences::Item* Preferences::find(const QString& id) const {
  for (const auto& page : pages_) {
    for (const auto& item : page.items) {
      if (item.id == id) return &item;
    }
  }
  return nullptr;
}

QVariant Preferences::value(const QString& id) const {
  const auto* item = find(id);
  return item && item->get ? item->get() : QVariant();
}

void Preferences::set(const QString& id, const QVariant& value) {
  if (const auto* item = find(id); item && item->set) item->set(value);
}

QVariantList Preferences::options(const QString& id) const {
  QVariantList result;
  if (const auto* item = find(id); item && item->options) {
    for (const auto& option : item->options()) result.append(QVariant(QVariantList{option.value, option.label, option.icon}));
  }
  return result;
}

QVariantList Preferences::rows(const QString& id) const {
  QVariantList result;
  if (const auto* item = find(id); item && item->rows) {
    for (const auto& row : item->rows()) {
      QVariantMap map{{"name", row.name}, {"detail", row.detail}, {"icon", row.icon}, {"values", row.values}};
      if (row.on) map["on"] = *row.on;
      result.append(map);
    }
  }
  return result;
}

QVariantList Preferences::ways(const QString& id) const {
  QVariantList result;
  if (const auto* item = find(id); item && item->ways) {
    for (const auto& way : item->ways()) {
      QStringList fields;
      for (const auto& field : way.fields) fields.append(field.title);
      result.append(QVariantMap{{"id", way.id}, {"title", way.title}, {"fields", fields}, {"path", way.path}});
    }
  }
  return result;
}

QString Preferences::add(const QString& id, const QStringList& values) {
  const auto* item = find(id);
  return item && item->add ? item->add(values) : QString();
}

void Preferences::remove(const QString& id, int row) {
  if (const auto* item = find(id); item && item->remove) item->remove(row);
}

QString Preferences::change(const QString& id, int row, const QStringList& values) {
  const auto* item = find(id);
  return item && item->change ? item->change(row, values) : QString();
}

void Preferences::enable(const QString& id, int row, bool on) {
  if (const auto* item = find(id); item && item->enable) item->enable(row, on);
}

void Preferences::move(const QString& id, int from, int to) {
  if (const auto* item = find(id); item && item->move) item->move(from, to);
}

QString Preferences::homeRelative(const QUrl& url) {
  const auto path = QDir::cleanPath(url.toLocalFile());
  const auto home = QDir::cleanPath(QDir::homePath());
  // A desktop's dialog can name the real folder where home, or a folder above it, is a link.
  const std::pair<QString, QString> forms[] = {{path, home}, {QFileInfo(path).canonicalFilePath(), QDir(home).canonicalPath()}};
  for (const auto& [file, root] : forms) {
    if (file.isEmpty() || root.isEmpty()) continue;
    if (file == root) return "~";
    if (file.startsWith(root + '/')) return "~" + file.mid(root.size());
  }
  return path;
}

bool Preferences::applies(const QString& id) const {
  const auto* item = find(id);
  return item && (!item->applies || item->applies());
}
