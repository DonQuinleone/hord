#include "app/settings.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>

#include "app/localmodel.h"
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
#include <QAccessibilityHints>
#endif

namespace {

constexpr qreal kFontSize = 14;
constexpr int kMotion = 140;
constexpr int kSaveAfter = 200;
#ifdef Q_OS_MACOS
constexpr bool kMac = true;
#else
constexpr bool kMac = false;
#endif

QString expanded(QString path) {
  if (path == "~" || path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
  return path;
}

constexpr qreal kProjectWidth = 13.5;
constexpr qreal kNarrowest = 8;
constexpr qreal kWidest = 40;

}  // namespace

QString Settings::directory() {
  if (const auto custom = qEnvironmentVariable("HORD_HOME"); !custom.isEmpty()) return custom;
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation).replace("Library/Preferences", ".config") + "/hord";
}

QStringList Settings::credits() {
  GhosttyString engine{};
  ghostty_build_info(GHOSTTY_BUILD_INFO_VERSION_STRING, &engine);
  return {tr("MIT licence"), "Qt " + QString(qVersion()), "libghostty-vt " + QString::fromUtf8(reinterpret_cast<const char*>(engine.ptr), engine.len),
          tr("Themes from iTerm2 Color Schemes"), tr("Logos from LobeHub Icons, trademarks of their owners")};
}

QString Settings::guide() {
  QFile file(":/guide.md");
  if (!file.open(QIODevice::ReadOnly)) return {};
  static const QRegularExpression picture("^!\\[.*\\]\\(.*\\)\n", QRegularExpression::MultilineOption);
  return QString::fromUtf8(file.readAll()).remove(picture).replace("](../", "](https://github.com/DonQuinleone/hord/blob/master/");
}

void Settings::spaceOut(QQuickTextDocument* document, qreal unit) {
  auto* text = document->textDocument();
  // One edit, so that the text is laid out once.
  QTextCursor all(text);
  all.beginEditBlock();
  for (auto block = text->begin(); block.isValid(); block = block.next()) {
    QTextCursor cursor(block);
    if (auto* table = cursor.currentTable()) {
      auto format = table->format();
      format.setCellPadding(unit * 0.35);
      format.setTopMargin(unit * 0.5);
      format.setBottomMargin(unit * 0.8);
      table->setFormat(format);
      continue;
    }
    auto format = block.blockFormat();
    const bool code = format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
    format.setTopMargin(format.headingLevel() ? unit * 1.2 : 0);
    format.setBottomMargin(code ? 0 : unit * (block.textList() && block.next().textList() ? 0.3 : 0.7));
    cursor.setBlockFormat(format);
  }
  all.endEditBlock();
}

Settings::Settings(QObject* parent) : QObject(parent) {
  // macOS otherwise lets Tab reach only text fields.
  QGuiApplication::styleHints()->setTabFocusBehavior(Qt::TabFocusAllControls);
  save_.setSingleShot(true);
  save_.setInterval(kSaveAfter);
  connect(&save_, &QTimer::timeout, this, &Settings::save);
  QDir().mkpath(directory());
  load();
  loadRules();
  if (redact()) keepRedactRules();
  auto* watcher = new QFileSystemWatcher({directory()}, this);
  for (const auto& file : {path(), rulesPath()}) {
    if (QFile::exists(file)) watcher->addPath(file);
  }
  const auto reload = [this, watcher] {
    // Saving replaces a file, so watch the one that is there now.
    for (const auto& file : {path(), rulesPath()}) {
      watcher->removePath(file);
      if (QFile::exists(file)) watcher->addPath(file);
    }
    load();
    loadRules();
  };
  connect(watcher, &QFileSystemWatcher::directoryChanged, this, reload);
  connect(watcher, &QFileSystemWatcher::fileChanged, this, reload);
  connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Settings::changed);
  localModel_ = new LocalModel(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
  connect(QGuiApplication::styleHints()->accessibility(), &QAccessibilityHints::motionPreferenceChanged, this, &Settings::changed);
#endif
}

int Settings::motion() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
  if (QGuiApplication::styleHints()->accessibility()->motionPreference() == Qt::MotionPreference::ReducedMotion) return 0;
#endif
  return animations() ? kMotion : 0;
}

Settings::~Settings() {
  if (save_.isActive()) save();
}

void Settings::load() {
  QFile file(path());
  QJsonObject next;
  readable_ = true;
  if (file.open(QIODevice::ReadOnly)) {
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
      // Never write over a file the user is part way through editing.
      readable_ = false;
      emit problem(tr("Settings file: %1").arg(error.errorString()));
      next = values_;
    } else {
      next = document.object();
    }
  }
  for (auto it = pending_.begin(); it != pending_.end(); ++it) next[it.key()] = it.value();
  for (const auto& key : forgotten_) next.remove(key);
  const bool first = keymap_.shortcut("search").isEmpty();
  if (next == values_ && !first) return;
  values_ = next;
  loadKeys();
  if (const auto bad = keymap_.problems(); !bad.isEmpty()) emit problem(tr("Unknown shortcut: %1").arg(bad.join(", ")));
  for (const auto& name : {darkTheme(), lightTheme()}) {
    if (!Theme::find(name)) emit problem(tr("Unknown theme: %1").arg(name));
  }
  emit changed();
}

QJsonValue Settings::value(const QString& key, const QJsonValue& fallback) const {
  const auto found = values_.value(key);
  return found.type() == fallback.type() ? found : fallback;
}

void Settings::set(const QString& key, const QJsonValue& value) {
  if (values_.value(key) == value) return;
  values_[key] = value;
  pending_[key] = value;
  if (key == "keys" || key == "keymap" || key == "macros") loadKeys();
  emit changed();
  if (readable_) save_.start();
}

void Settings::forget(const QString& key) {
  if (!values_.contains(key)) return;
  values_.remove(key);
  pending_.remove(key);
  forgotten_.append(key);
  if (readable_) save_.start();
}

void Settings::loadKeys() {
  keymap_.load(keymapName(), values_.value("keys").toObject());
  emit keysChanged();
}

void Settings::save() {
  save_.stop();
  // Pick up anything another program has written in the meantime.
  load();
  if (!readable_) return;
  pending_ = {};
  forgotten_.clear();
  QSaveFile file(path());
  if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(values_).toJson()) < 0 || !file.commit()) {
    emit problem(tr("Settings file: %1").arg(file.errorString()));
  }
}

QString Settings::font() const {
  const auto system = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
  for (const auto& family : {value("font", "").toString(), system, QStringLiteral("Menlo"), QStringLiteral("DejaVu Sans Mono")}) {
    if (!family.isEmpty() && QFontDatabase::hasFamily(family)) return family;
  }
  return system;
}

qreal Settings::fontSize() const { return std::clamp(value("fontSize", kFontSize).toDouble(), kSmallestText, kLargestText); }

void Settings::setFontSize(qreal size) { set("fontSize", std::clamp(size, kSmallestText, kLargestText)); }

void Settings::resetFontSize() { setFontSize(value("normalFontSize", kFontSize).toDouble()); }

QString Settings::keymapName() const {
  const auto name = value("keymap", "standard").toString();
  return Keymap::sets().contains(name) ? name : "standard";
}

QStringList Settings::fonts() {
  QStringList result;
  for (const auto& family : QFontDatabase::families()) {
    if (QFontDatabase::isFixedPitch(family) && !QFontDatabase::isPrivateFamily(family)) result.append(family);
  }
  return result;
}

QList<HostSource> Settings::hostSources() const {
  QList<HostSource> result;
  if (!values_.contains("hosts")) {
    // How version 0.1 kept its inventories.
    for (const auto& path : value("ansible", QJsonArray()).toArray()) result.append({"ansible", path.toString(), {}, {}});
  }
  for (const auto& written : value("hosts", QJsonArray()).toArray()) {
    const auto entry = written.toObject();
    result.append({entry["from"].toString(), entry["path"].toString(), entry["name"].toString(), entry["command"].toString()});
  }
  return result;
}

void Settings::setHostSources(const QList<HostSource>& sources) {
  QJsonArray list;
  for (const auto& source : sources) {
    QJsonObject entry{{"from", source.from}};
    if (!source.path.isEmpty()) entry["path"] = source.path;
    if (!source.name.isEmpty()) entry["name"] = source.name;
    if (!source.command.isEmpty()) entry["command"] = source.command;
    list.append(entry);
  }
  set("hosts", list);
}

QString Settings::addHostSource(const HostSource& source) {
  auto added = source;
  added.path = source.path.trimmed();
  added.command = source.command.trimmed();
  added.name = source.name.trimmed().isEmpty() ? added.command : source.name.trimmed();
  const bool needsPath = source.from == "ansible" || source.from == "terraform";
  if (needsPath && (added.path.isEmpty() || !QFileInfo::exists(expanded(added.path)))) return tr("Not found: %1").arg(added.path);
  if (source.from == "command" && added.command.isEmpty()) return tr("Command missing");
  auto list = hostSources();
  if (!list.contains(added)) list.append(added);
  setHostSources(list);
  return {};
}

void Settings::removeHostSource(int index) {
  auto list = hostSources();
  if (index < 0 || index >= list.size()) return;
  list.removeAt(index);
  setHostSources(list);
}

QString StatusPart::label() const {
  if (id == "terminal") return Settings::tr("Project and terminal");
  if (id == "branch") return Settings::tr("Git branch");
  if (id == "folder") return Settings::tr("Folder");
  if (id == "host") return Settings::tr("Host");
  if (id == "result") return Settings::tr("Last command");
  if (id == "time") return Settings::tr("Time");
  if (id == "hints") return Settings::tr("Shortcuts");
  if (id == "space") return Settings::tr("Space");
  return name;
}

QList<StatusPart> Settings::statusParts() const {
  QList<StatusPart> result;
  for (const auto& written : value("statusParts", QJsonArray{"terminal", "branch", "space", "hints", "time"}).toArray()) {
    const auto entry = written.toObject();
    if (!entry.isEmpty()) result.append({"command", entry["name"].toString(), entry["command"].toString(), std::max(1, entry["every"].toInt(30))});
    else if (StatusPart part{written.toString()}; !part.label().isEmpty()) result.append(part);
  }
  return result;
}

void Settings::setStatusParts(const QList<StatusPart>& parts) {
  QJsonArray list;
  for (const auto& part : parts) {
    if (part.id == "command") list.append(QJsonObject{{"name", part.name}, {"command", part.command}, {"every", part.every}});
    else list.append(part.id);
  }
  set("statusParts", list);
}

QString Settings::addStatusPart(const StatusPart& part) {
  if (part.id == "command" && part.name.trimmed().isEmpty()) return tr("Name missing");
  if (part.id == "command" && part.command.trimmed().isEmpty()) return tr("Command missing");
  setStatusParts(statusParts() << part);
  return {};
}

void Settings::moveStatusPart(int from, int to) {
  auto parts = statusParts();
  if (from < 0 || to < 0 || from >= parts.size() || to >= parts.size()) return;
  parts.move(from, to);
  setStatusParts(parts);
}

void Settings::removeStatusPart(int index) {
  auto parts = statusParts();
  if (index < 0 || index >= parts.size()) return;
  parts.removeAt(index);
  setStatusParts(parts);
}

QList<Macro> Settings::macros() const {
  QList<Macro> result;
  for (const auto& written : value("macros", QJsonArray()).toArray()) {
    const auto entry = written.toObject();
    result.append({entry["name"].toString(), entry["command"].toString(), entry["then"].toString("copy")});
  }
  return result;
}

QStringList Settings::macroNames() const {
  QStringList result;
  for (const auto& macro : macros()) result.append(macro.name);
  return result;
}

void Settings::setMacros(const QList<Macro>& macros) {
  QJsonArray list;
  for (const auto& macro : macros) list.append(QJsonObject{{"name", macro.name}, {"command", macro.command}, {"then", macro.then}});
  set("macros", list);
}

QString Settings::addMacro(const Macro& macro) {
  const Macro added{macro.name.trimmed(), macro.command.trimmed(), macro.then};
  if (added.name.isEmpty()) return tr("Name missing");
  if (added.command.isEmpty()) return tr("Command missing");
  // Shortcuts find a macro by its name.
  if (macroNames().contains(added.name)) return tr("There is a macro called %1").arg(added.name);
  setMacros(macros() << added);
  return {};
}

void Settings::removeMacro(int index) {
  auto list = macros();
  if (index < 0 || index >= list.size()) return;
  resetShortcut(kMacroPrefix + list[index].name);
  list.removeAt(index);
  setMacros(list);
}

QString Settings::addTool(const QString& name, const QString& command) {
  if (command.trimmed().isEmpty()) return tr("Command missing");
  auto list = tools();
  list.append(QJsonObject{{"name", name.trimmed().isEmpty() ? command.trimmed() : name.trimmed()}, {"command", command.trimmed()}, {"icon", "tool"}});
  set("tools", list);
  return {};
}

QString Settings::addStartProject(const QString& name, const QString& folder) {
  if (name.trimmed().isEmpty()) return tr("Name missing");
  auto path = folder.trimmed();
  if (path.startsWith("~")) path.replace(0, 1, QDir::homePath());
  if (!path.isEmpty() && !QFileInfo(path).isDir()) return tr("No such folder");
  auto list = startProjects();
  list.append(QJsonObject{{"name", name.trimmed()}, {"colour", int(list.size())}, {"folder", folder.trimmed()}});
  setStartProjects(list);
  return {};
}

void Settings::removeStartProject(int index) {
  auto list = startProjects();
  if (index < 0 || index >= list.size()) return;
  list.removeAt(index);
  setStartProjects(list);
}

void Settings::setRedact(bool on) {
  set("redact", on);
  if (on) keepRedactRules();
}

QString Settings::redactWith() const {
  const auto with = value("redactWith", redactModel() == "none" ? "patterns" : "model").toString();
  return with == "patterns" ? with : "model";
}

void Settings::loadRules() {
  QList<RedactRule> next;
  rulesReadable_ = true;
  QFile file(rulesPath());
  if (!file.exists()) {
    next = stockRules();
    // What older versions kept in the settings file.
    for (const auto& glob : value("redactPatterns", QJsonArray()).toArray()) next.append({glob.toString(), "glob", glob.toString()});
  } else {
    QJsonParseError error{};
    const auto document = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll(), &error) : QJsonDocument();
    if (!document["rules"].isArray()) {
      // Never write over a file the user is part way through editing.
      rulesReadable_ = false;
      const auto why = !file.isOpen() ? file.errorString() : error.error != QJsonParseError::NoError ? error.errorString() : tr("no list of rules");
      emit problem(tr("Redaction rules file: %1").arg(why));
      next = rules_.isEmpty() ? stockRules() : rules_;
    } else {
      next = ::redactRules(document["rules"].toArray());
    }
  }
  if (next == rules_) return;
  rules_ = next;
  emit changed();
}

QString Settings::saveRules(const QList<RedactRule>& rules) {
  if (!rulesReadable_) return tr("The redaction rules file needs mending first");
  const bool first = !QFile::exists(rulesPath());
  QSaveFile file(rulesPath());
  if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(QJsonObject{{"rules", redactRulesJson(rules)}}).toJson()) < 0 || !file.commit()) {
    return tr("Redaction rules file: %1").arg(file.errorString());
  }
  if (first) forget("redactPatterns");
  if (rules != rules_) {
    rules_ = rules;
    emit changed();
  }
  return {};
}

void Settings::keepRedactRules() {
  if (QFile::exists(rulesPath())) return;
  if (const auto wrong = saveRules(rules_); !wrong.isEmpty()) emit problem(wrong);
}

QString Settings::problemWith(const RedactRule& rule) const {
  if (rule.name.trimmed().isEmpty()) return tr("Name missing");
  if (rule.pattern.trimmed().isEmpty()) return tr("Pattern missing");
  if (rule.kind == "glob") return rule.pattern.trimmed().contains(QRegularExpression(R"(\s)")) ? tr("A glob matches one word, without spaces") : QString();
  if (rule.kind != "regex") return tr("Unknown kind of rule: %1").arg(rule.kind);
  const QRegularExpression pattern(rule.pattern);
  return pattern.isValid() ? QString() : tr("Regular expression: %1").arg(pattern.errorString());
}

QString Settings::addRedactRule(const RedactRule& rule) {
  if (const auto wrong = problemWith(rule); !wrong.isEmpty()) return wrong;
  return saveRules(QList(rules_) << rule);
}

QString Settings::changeRedactRule(int index, const RedactRule& rule) {
  if (index < 0 || index >= rules_.size()) return tr("No such rule");
  if (const auto wrong = problemWith(rule); !wrong.isEmpty()) return wrong;
  auto list = rules_;
  list[index] = rule;
  return saveRules(list);
}

QString Settings::removeRedactRule(int index) {
  if (index < 0 || index >= rules_.size()) return tr("No such rule");
  auto list = rules_;
  list.removeAt(index);
  return saveRules(list);
}

QString Settings::restoreRedactRules() {
  auto list = stockRules();
  for (const auto& rule : rules_) {
    if (std::none_of(list.begin(), list.end(), [&](const RedactRule& stock) { return stock.name == rule.name; })) list.append(rule);
  }
  return saveRules(list);
}

void Settings::removeTool(int index) {
  auto list = tools();
  if (index < 0 || index >= list.size()) return;
  list.removeAt(index);
  set("tools", list);
}

QString Settings::label(const QString& action) {
  for (const auto& entry : Keymap::actions()) {
    if (action == entry.id) return tr(entry.label);
  }
  return action.startsWith(kMacroPrefix) ? tr("Run macro: %1").arg(action.mid(kMacroPrefix.size())) : QString();
}

QVariantList Settings::shortcuts() const {
  const auto own = values_.value("keys").toObject()["terminal"].toObject();
  QVariantList result;
  const auto add = [&](const QString& id) {
    const bool changed = std::any_of(own.begin(), own.end(), [&](const QJsonValue& value) { return value.toString() == id; });
    result.append(QVariantMap{{"id", id},
                              {"label", label(id)},
                              {"keys", keymap_.shortcuts(id).join(", ")},
                              {"changed", changed}});
  };
  for (const auto& name : macroNames()) add(kMacroPrefix + name);
  for (const auto& entry : Keymap::actions()) add(entry.id);
  return result;
}

QString Settings::setShortcut(const QString& action, int key, int modifiers) {
  const QKeyEvent event(QEvent::KeyPress, key, Qt::KeyboardModifiers(modifiers));
  const QList<int> sequence = {Keymap::combination(event)};
  const bool types = !(modifiers & int(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && (key < Qt::Key_Escape || !(modifiers & Qt::ShiftModifier)) &&
                     !(key >= Qt::Key_F1 && key <= Qt::Key_F35);
  if (types || Keymap::parse(Keymap::text(sequence), kMac) != sequence) return "refused";
  const auto before = keymap_.action(sequence);
  setKeys(action, sequence);
  return before == action ? QString() : label(before);
}

void Settings::removeShortcut(const QString& action) { setKeys(action, {}); }

void Settings::setKeys(const QString& action, const QList<int>& sequence) {
  auto keys = values_.value("keys").toObject();
  auto own = keys["terminal"].toObject();
  for (const auto& old : keymap_.sequences(action)) {
    for (const auto& written : own.keys()) {
      if (Keymap::parse(written, kMac) == old) own.remove(written);
    }
    own[Keymap::text(old)] = QJsonValue();
  }
  if (!sequence.isEmpty()) own[Keymap::text(sequence)] = action;
  keys["terminal"] = own;
  set("keys", keys);
}

void Settings::resetShortcut(const QString& action) {
  Keymap original;
  original.load(keymapName(), {});
  const auto defaults = original.sequences(action);
  auto keys = values_.value("keys").toObject();
  auto own = keys["terminal"].toObject();
  for (const auto& written : own.keys()) {
    if (own[written].toString() == action || defaults.contains(Keymap::parse(written, kMac))) own.remove(written);
  }
  keys["terminal"] = own;
  set("keys", keys);
}

QStringList Settings::markedHosts() const {
  QStringList result;
  for (const auto& host : value("markedHosts", QJsonArray()).toArray()) result.append(host.toString());
  return result;
}

bool Settings::marks(const QString& host, const QStringList& groups) const {
  const auto marked = markedHosts();
  return marked.contains(host) || std::any_of(groups.begin(), groups.end(), [&](const QString& group) { return marked.contains(group); });
}

void Settings::setHostMarked(const QString& host, bool marked) {
  auto hosts = markedHosts();
  hosts.removeAll(host);
  if (marked) hosts.append(host);
  set("markedHosts", QJsonArray::fromStringList(hosts));
}

QJsonArray Settings::tools() const { return value("tools", QJsonArray()).toArray(); }

bool Settings::dark() const {
  if (const auto* theme = Theme::find(preview_)) return theme->terminal.dark;
  const auto choice = theme();
  if (choice == "dark" || choice == "light") return choice == "dark";
  return QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
}

const Theme& Settings::colourTheme() const {
  if (const auto* theme = Theme::find(preview_)) return *theme;
  const auto* theme = Theme::find(dark() ? darkTheme() : lightTheme());
  return theme && theme->terminal.dark == dark() ? *theme : Theme::all()[dark() ? 0 : 1];
}

QVariantMap Settings::glass() const {
  QVariantMap result;
  for (const auto* name : {"ground", "panel"}) {
    auto colour = colours()[name].value<QColor>();
    colour.setAlphaF(1 - transparency() / 100.0f);
    result[name] = colour;
  }
  return result;
}

QString Settings::cursorTrail() const {
  const auto style = value("cursorTrail", "off").toString();
  // Before there were styles, this was the length.
  return style == "short" || style == "long" ? "smear" : style;
}

QString Settings::cursorTrailLength() const {
  const auto old = value("cursorTrail", "off").toString();
  return value("cursorTrailLength", old == "long" ? "long" : "short").toString();
}

const QStringList& Settings::projectColourIds() {
  static const QStringList ids = {"teal", "orange", "green", "purple", "pink", "gold", "blue", "grey"};
  return ids;
}

hord::Colours Settings::terminalColours() const {
  auto colours = colourTheme().terminal;
  const auto choice = cursorColour();
  const auto index = projectColourIds().indexOf(choice);
  const QColor chosen = index >= 0 ? QColor(colourTheme().projects.value(index).toString()) : choice.startsWith('#') ? QColor(choice) : QColor();
  if (chosen.isValid()) colours.cursor = {uint8_t(chosen.red()), uint8_t(chosen.green()), uint8_t(chosen.blue())};
  return colours;
}

GhosttyCursorStyle Settings::cursorStyle() const {
  const auto shape = cursor();
  return shape == "bar"         ? GHOSTTY_CURSOR_STYLE_BAR
         : shape == "underline" ? GHOSTTY_CURSOR_STYLE_UNDERLINE
         : shape == "outline"   ? GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW
                                : GHOSTTY_CURSOR_STYLE_BLOCK;
}

void Settings::chooseTheme(const QString& name) {
  const auto* chosen = Theme::find(name);
  if (!chosen) return;
  const bool dark = chosen->terminal.dark;
  setThemeFor(dark, name);
  if (this->dark() != dark) setTheme(dark ? "dark" : "light");
}

void Settings::previewTheme(const QString& name) {
  if (name == preview_) return;
  preview_ = name;
  emit changed();
}

qreal Settings::projectWidth() const { return qBound(kNarrowest, value("projectWidth", kProjectWidth).toDouble(), kWidest); }

void Settings::setProjectWidth(qreal width) {
  set("compactProjects", width < kNarrowest - 1);
  if (!compactProjects()) set("projectWidth", qBound(kNarrowest, width, kWidest));
}

void Settings::resetProjectWidth() { setProjectWidth(kProjectWidth); }

void Settings::stepProjectWidth(int by) {
  set("showProjects", true);
  if (!compactProjects()) return setProjectWidth(by < 0 && projectWidth() <= kNarrowest ? 0 : projectWidth() + 2 * by);
  if (by > 0) set("compactProjects", false);
}
