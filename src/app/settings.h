#pragma once

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "app/keymap.h"
#include "core/terminal.h"

class Settings : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QString font READ font NOTIFY changed)
  Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY changed)
  Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
  Q_PROPERTY(QString keymap READ keymapName WRITE setKeymapName NOTIFY changed)
  Q_PROPERTY(bool keepRunning READ keepRunning WRITE setKeepRunning NOTIFY changed)
  Q_PROPERTY(bool showProjects READ showProjects WRITE setShowProjects NOTIFY changed)
  Q_PROPERTY(QVariantMap colours READ colours NOTIFY changed)
  Q_PROPERTY(QVariantList projectColours READ projectColours NOTIFY changed)

 public:
  explicit Settings(QObject* parent = nullptr);

  static QString directory();
  Q_INVOKABLE QString path() const { return directory() + "/settings.json"; }

  QString font() const;
  qreal fontSize() const;
  void setFontSize(qreal size);
  QString theme() const { return value("theme", "system").toString(); }
  void setTheme(const QString& theme) { set("theme", theme); }
  QString keymapName() const;
  void setKeymapName(const QString& name) { set("keymap", name); }
  bool keepRunning() const { return value("keepRunning", false).toBool(); }
  void setKeepRunning(bool keep) { set("keepRunning", keep); }
  bool showProjects() const { return value("showProjects", false).toBool(); }
  void setShowProjects(bool show) { set("showProjects", show); }
  QString optionAsAlt() const { return value("optionAsAlt", "none").toString(); }
  QStringList ansible() const;
  QJsonArray tools() const;

  bool dark() const;
  QVariantMap colours() const;
  QVariantList projectColours() const;
  hord::Colours terminalColours() const;

  Keymap& keymap() { return keymap_; }
  const Keymap& keymap() const { return keymap_; }

 public slots:
  void load();
  void resetFontSize();

 signals:
  void changed();
  void problem(const QString& text);

 private:
  QJsonValue value(const QString& key, const QJsonValue& fallback) const;
  void set(const QString& key, const QJsonValue& value);

  QJsonObject values_;
  bool readable_ = true;
  Keymap keymap_;
};
