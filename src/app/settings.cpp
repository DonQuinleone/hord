#include "app/settings.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyleHints>

namespace {

constexpr qreal kFontSize = 14;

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

Settings::Settings(QObject* parent) : QObject(parent) {
  QDir().mkpath(directory());
  load();
  auto* watcher = new QFileSystemWatcher({directory()}, this);
  if (QFile::exists(path())) watcher->addPath(path());
  const auto reload = [this, watcher] {
    if (QFile::exists(path()) && !watcher->files().contains(path())) watcher->addPath(path());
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
  keymap_.load(keymapName(), values_["keys"].toObject());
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
  keymap_.load(keymapName(), values_["keys"].toObject());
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

QStringList Settings::ansible() const {
  QStringList result;
  for (const auto& entry : value("ansible", QJsonArray()).toArray()) {
    auto path = entry.toString();
    if (path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
    result.append(path);
  }
  return result;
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
