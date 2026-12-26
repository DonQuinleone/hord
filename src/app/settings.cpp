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

namespace {

constexpr qreal kFontSize = 14;
#ifdef Q_OS_MACOS
constexpr bool kMac = true;
#else
constexpr bool kMac = false;
#endif

QString expanded(QString path) {
  if (path == "~" || path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
  return path;
}

struct Palette {
  const char* ground;
  const char* panel;
  const char* raised;
  const char* line;
  const char* text;
  const char* soft;
  const char* block;
  const char* onProject;
  const char* projects[8];
  const char* terminal[16];
};

constexpr Palette kDark = {
    "#1f1f28", "#16161d", "#2a2a37", "#54546d", "#f2ecd0", "#c8c093", "#2d3348", "#16161d",
    {"#5fc9d8", "#ff9e64", "#a6d06a", "#b8a0e0", "#ff8fa3", "#e6c384", "#8fb4f0", "#d0d0d8"},
    {"#16161d", "#ff6b76", "#98bb6c", "#ffb454", "#8fb4f0", "#b8a0e0", "#7fd0c0", "#dcd7ba",
     "#8a8a99", "#ff8f98", "#b2d684", "#ffc987", "#abc8f8", "#cdb9ee", "#9ee0d2", "#f2ecd0"}};

constexpr Palette kLight = {
    "#fbf8e6", "#ebe5c4", "#fffdf2", "#8a8468", "#23232f", "#4b4b5c", "#dde4f2", "#ffffff",
    {"#00707f", "#a84600", "#466f0c", "#5b3a94", "#a8143f", "#7a5300", "#1f4f9c", "#4b4b5c"},
    {"#23232f", "#a8142a", "#3f6318", "#8a4b00", "#1f4f9c", "#5b3a94", "#00646a", "#5a5a68",
     "#4b4b5c", "#b81830", "#466f0c", "#8f5000", "#285db3", "#6a45a8", "#00707f", "#23232f"}};

GhosttyColorRgb rgb(const char* name) {
  const QColor colour(name);
  return {static_cast<uint8_t>(colour.red()), static_cast<uint8_t>(colour.green()), static_cast<uint8_t>(colour.blue())};
}

}  // namespace

QString Settings::directory() {
  if (const auto custom = qEnvironmentVariable("HORD_HOME"); !custom.isEmpty()) return custom;
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation).replace("Library/Preferences", ".config") + "/hord";
}

QString Settings::guide() {
  QFile file(":/guide.md");
  if (!file.open(QIODevice::ReadOnly)) return {};
  static const QRegularExpression picture("^!\\[.*\\]\\(.*\\)\n", QRegularExpression::MultilineOption);
  return QString::fromUtf8(file.readAll()).remove(picture).replace("](../", "](https://github.com/DonQuinleone/hord/blob/master/");
}

void Settings::spaceOut(QQuickTextDocument* document, qreal unit) {
  auto* text = document->textDocument();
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
}

Settings::Settings(QObject* parent) : QObject(parent) {
  // macOS otherwise lets Tab reach only text fields.
  QGuiApplication::styleHints()->setTabFocusBehavior(Qt::TabFocusAllControls);
  QDir().mkpath(directory());
  load();
  auto* watcher = new QFileSystemWatcher({directory()}, this);
  if (QFile::exists(path())) watcher->addPath(path());
  const auto reload = [this, watcher] {
    // Saving replaces the file, so watch the one that is there now.
    watcher->removePath(path());
    watcher->addPath(path());
    load();
  };
  connect(watcher, &QFileSystemWatcher::directoryChanged, this, reload);
  connect(watcher, &QFileSystemWatcher::fileChanged, this, reload);
  connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Settings::changed);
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
  const bool first = keymap_.shortcut("search").isEmpty();
  if (next == values_ && !first) return;
  values_ = next;
  keymap_.load(keymapName(), values_.value("keys").toObject());
  if (const auto bad = keymap_.problems(); !bad.isEmpty()) emit problem(tr("Unknown shortcut: %1").arg(bad.join(", ")));
  emit changed();
}

QJsonValue Settings::value(const QString& key, const QJsonValue& fallback) const {
  const auto found = values_.value(key);
  return found.type() == fallback.type() ? found : fallback;
}

void Settings::set(const QString& key, const QJsonValue& value) {
  if (values_.value(key) == value) return;
  values_[key] = value;
  keymap_.load(keymapName(), values_.value("keys").toObject());
  emit changed();
  if (!readable_) return;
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

qreal Settings::fontSize() const { return std::clamp(value("fontSize", kFontSize).toDouble(), 6.0, 200.0); }

void Settings::setFontSize(qreal size) { set("fontSize", std::clamp(size, 6.0, 200.0)); }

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

QStringList Settings::inventories() const {
  QStringList result;
  for (const auto& entry : value("ansible", QJsonArray()).toArray()) result.append(entry.toString());
  return result;
}

QStringList Settings::ansible() const {
  auto result = inventories();
  for (auto& path : result) path = expanded(path);
  return result;
}

QString Settings::addInventory(const QString& path) {
  const auto text = path.trimmed();
  if (text.isEmpty() || !QFileInfo::exists(expanded(text))) return tr("Not found: %1").arg(text);
  auto list = value("ansible", QJsonArray()).toArray();
  if (!list.contains(text)) list.append(text);
  set("ansible", list);
  return {};
}

void Settings::removeInventory(int index) {
  auto list = value("ansible", QJsonArray()).toArray();
  if (index < 0 || index >= list.size()) return;
  list.removeAt(index);
  set("ansible", list);
}

QString Settings::addTool(const QString& name, const QString& command) {
  if (command.trimmed().isEmpty()) return tr("Command missing");
  auto list = tools();
  list.append(QJsonObject{{"name", name.trimmed().isEmpty() ? command.trimmed() : name.trimmed()}, {"command", command.trimmed()}, {"icon", "tool"}});
  set("tools", list);
  return {};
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
  return {};
}

QVariantList Settings::shortcuts() const {
  const auto own = values_.value("keys").toObject()["terminal"].toObject();
  QVariantList result;
  for (const auto& entry : Keymap::actions()) {
    const bool changed = std::any_of(own.begin(), own.end(), [&](const QJsonValue& value) { return value.toString() == entry.id; });
    result.append(QVariantMap{{"id", entry.id},
                              {"label", tr(entry.label)},
                              {"keys", keymap_.shortcut(entry.id)},
                              {"commandKeys", keymap_.shortcuts(entry.id, Keymap::CommandMode).join(", ")},
                              {"changed", changed}});
  }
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

QJsonArray Settings::tools() const { return value("tools", QJsonArray()).toArray(); }

bool Settings::dark() const {
  const auto choice = theme();
  if (choice == "dark" || choice == "light") return choice == "dark";
  return QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
}

QVariantMap Settings::colours() const {
  const auto& p = dark() ? kDark : kLight;
  return {{"ground", p.ground}, {"panel", p.panel}, {"raised", p.raised}, {"line", p.line},
          {"text", p.text},     {"soft", p.soft},   {"block", p.block},   {"onProject", p.onProject}};
}

QVariantList Settings::projectColours() const {
  QVariantList result;
  for (const char* colour : (dark() ? kDark : kLight).projects) result.append(QString(colour));
  return result;
}

hord::Colours Settings::terminalColours() const {
  const auto& p = dark() ? kDark : kLight;
  hord::Colours colours;
  colours.dark = dark();
  colours.background = rgb(p.ground);
  colours.foreground = rgb(p.text);
  colours.cursor = rgb(p.text);
  for (size_t i = 0; i < 16; ++i) colours.palette[i] = rgb(p.terminal[i]);
  return colours;
}
