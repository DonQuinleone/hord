#include "app/preferences.h"

#include <QDesktopServices>
#include <QUrl>

#include "app/settings.h"
#include "app/workspace.h"

Preferences::Preferences(Settings* settings, Workspace* workspace, QObject* parent) : QObject(parent), settings_(settings) {
  connect(settings, &Settings::changed, this, &Preferences::changed);
  connect(settings, &Settings::keysChanged, this, &Preferences::changed);
  connect(workspace, &Workspace::toolsChanged, this, &Preferences::changed);
  connect(workspace, &Workspace::inventoryStatusChanged, this, &Preferences::changed);

  const auto theme = [=](const QString& id, const QString& title, bool dark) {
    return Item{
        .id = id,
        .title = title,
        .kind = Picker,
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
        .preview = [=](const QString& name) { settings->previewTheme(name); },
    };
  };
  const auto options = [](QList<Option> list) { return [=] { return list; }; };

  pages_ = {
      {"general",
       tr("General"),
       "gearshape",
       {
           {.id = "opens",
            .title = tr("When Hord opens"),
            .kind = Choice,
            .get = [=] { return settings->opens(); },
            .set = [=](const QVariant& value) { settings->setOpens(value.toString()); },
            .options = options({{"home", tr("Home only")},
                                {"projects", tr("Projects from last time")},
                                {"terminals", tr("Projects and terminals from last time")},
                                {"chosen", tr("Projects I choose")}})},
           {.id = "start-projects",
            .title = tr("Projects I choose"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& project : settings->startProjects()) result.append({project.toObject()["name"].toString(), project.toObject()["folder"].toString()});
                  return result;
                },
            .fields = {{tr("Name")}, {tr("Folder for new terminals")}},
            .add = [=](const QStringList& values) { return settings->addStartProject(values.value(0), values.value(1)); },
            .remove = [=](int row) { settings->removeStartProject(row); },
            .applies = [=] { return settings->opens() == "chosen"; }},
           {.id = "use-open-projects",
            .title = tr("Use Open Projects"),
            .kind = Button,
            .set = [=](const QVariant&) { workspace->startWithTheseProjects(); },
            .applies = [=] { return settings->opens() == "chosen"; }},
           {.id = "window",
            .title = tr("Window"),
            .kind = Choice,
            .get = [=] { return settings->window(); },
            .set = [=](const QVariant& value) { settings->setWindow(value.toString()); },
            .options = options({{"last", tr("As I left it")}, {"maximised", tr("Maximised")}, {"full-screen", tr("Full screen")}})},
           {.id = "keep-running",
            .title = tr("When Hord closes"),
            .kind = Choice,
            .get = [=] { return settings->keepRunning() ? "keep" : "end"; },
            .set = [=](const QVariant& value) { settings->setKeepRunning(value == "keep"); },
            .options = options({{"end", tr("End terminals")}, {"keep", tr("Keep terminals running")}})},
           {.id = "hold-to-quit",
            .title = tr("Hold the shortcut to quit"),
            .kind = Switch,
            .get = [=] { return settings->holdToQuit(); },
            .set = [=](const QVariant& value) { settings->setHoldToQuit(value.toBool()); }},
           {.id = "hold-to-close",
            .title = tr("Hold the shortcut to close a terminal"),
            .kind = Switch,
            .get = [=] { return settings->holdToClose(); },
            .set = [=](const QVariant& value) { settings->setHoldToClose(value.toBool()); }},
           {.id = "settings-file",
            .title = tr("Open Settings File"),
            .kind = Button,
            .set = [=](const QVariant&) { QDesktopServices::openUrl(QUrl::fromLocalFile(settings->path())); }},
       }},
      {"appearance",
       tr("Appearance"),
       "paintpalette",
       {
           {.id = "theme",
            .title = tr("Appearance"),
            .kind = Choice,
            .get = [=] { return settings->theme(); },
            .set = [=](const QVariant& value) { settings->setTheme(value.toString()); },
            .options = options({{"system", tr("Follow the system")}, {"dark", tr("Dark")}, {"light", tr("Light")}})},
           theme("dark-theme", tr("Dark theme"), true),
           theme("light-theme", tr("Light theme"), false),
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
            .get = [=] { return settings->fontSize(); },
            .set = [=](const QVariant& value) { settings->setFontSize(value.toDouble()); },
            .least = Settings::kSmallestText,
            .most = Settings::kLargestText},
           {.id = "project-list",
            .title = tr("Project list"),
            .kind = Choice,
            .get = [=] { return !settings->showProjects() ? "hidden" : settings->compactProjects() ? "compact" : "full"; },
            .set =
                [=](const QVariant& value) {
                  settings->setShowProjects(value != "hidden");
                  if (value != "hidden") settings->setCompactProjects(value == "compact");
                },
            .options = options({{"full", tr("Full")}, {"compact", tr("Compact")}, {"hidden", tr("Hidden")}})},
       }},
      {"terminal",
       tr("Terminal"),
       "terminal",
       {
           {.id = "mark-commands",
            .title = tr("Mark commands in bash, zsh and fish"),
            .kind = Switch,
            .get = [=] { return settings->markCommands(); },
            .set = [=](const QVariant& value) { settings->setMarkCommands(value.toBool()); }},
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
       "keyboard",
       {
           {.id = "keymap",
            .title = tr("Shortcut set"),
            .kind = Choice,
            .get = [=] { return settings->keymapName(); },
            .set = [=](const QVariant& value) { settings->setKeymapName(value.toString()); },
            .options = options({{"standard", tr("Standard")}, {"vim", "Vim"}, {"emacs", "Emacs"}, {"tmux", "tmux"}})},
           {.id = "shortcuts", .title = tr("Shortcuts"), .kind = Shortcuts},
       }},
      {"hosts",
       tr("Hosts"),
       "server.rack",
       {
           {.id = "inventories",
            .title = tr("Ansible inventories"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  const auto paths = settings->inventories();
                  for (int i = 0; i < paths.size(); ++i) result.append({paths[i], workspace->inventoryStatus().value(i)});
                  return result;
                },
            .fields = {{tr("Folder or inventory file"), true}},
            .add = [=](const QStringList& values) { return settings->addInventory(values.value(0)); },
            .remove = [=](int row) { settings->removeInventory(row); }},
           {.id = "refresh-hosts", .title = tr("Refresh Hosts"), .kind = Button, .set = [=](const QVariant&) { workspace->refreshHosts(); }},
       }},
      {"tools",
       tr("AI Tools"),
       "sparkles",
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
                  for (const auto& name : workspace->toolNames()) result.append({name, name});
                  return result;
                }},
           {.id = "found-tools",
            .title = tr("Found on this computer"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& name : workspace->foundTools()) result.append({name, {}});
                  return result;
                }},
           {.id = "own-tools",
            .title = tr("Your own"),
            .kind = List,
            .rows =
                [=] {
                  QList<Row> result;
                  for (const auto& tool : settings->ownTools()) result.append({tool.toMap()["name"].toString(), tool.toMap()["command"].toString()});
                  return result;
                },
            .fields = {{tr("Name")}, {tr("Command")}},
            .add = [=](const QStringList& values) { return settings->addTool(values.value(0), values.value(1)); },
            .remove = [=](int row) { settings->removeTool(row); }},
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
      items.append(QVariantMap{{"id", item.id}, {"title", item.title}, {"kind", item.kind}, {"least", item.least}, {"most", item.most}, {"step", item.step}, {"fields", fields}});
    }
    result.append(QVariantMap{{"id", page.id}, {"title", page.title}, {"items", items}});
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
    for (const auto& option : item->options()) result.append(QVariant(QVariantList{option.value, option.label}));
  }
  return result;
}

QVariantList Preferences::rows(const QString& id) const {
  QVariantList result;
  if (const auto* item = find(id); item && item->rows) {
    for (const auto& row : item->rows()) result.append(QVariantMap{{"name", row.name}, {"detail", row.detail}});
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

bool Preferences::applies(const QString& id) const {
  const auto* item = find(id);
  return item && (!item->applies || item->applies());
}

#ifndef Q_OS_MACOS
Preferences::~Preferences() = default;
bool Preferences::show(const QString&) { return false; }
bool Preferences::takes(const QString&) { return false; }
#endif
