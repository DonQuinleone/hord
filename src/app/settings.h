#pragma once

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QQuickTextDocument>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "app/keymap.h"
#include "core/terminal.h"

class Settings : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QString font READ font WRITE setFont NOTIFY changed)
  Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY changed)
  Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
  Q_PROPERTY(QString keymap READ keymapName WRITE setKeymapName NOTIFY changed)
  Q_PROPERTY(bool keepRunning READ keepRunning WRITE setKeepRunning NOTIFY changed)
  Q_PROPERTY(bool showProjects READ showProjects WRITE setShowProjects NOTIFY changed)
  Q_PROPERTY(QString optionAsAlt READ optionAsAlt WRITE setOptionAsAlt NOTIFY changed)
  Q_PROPERTY(QStringList inventories READ inventories NOTIFY changed)
  Q_PROPERTY(QVariantList ownTools READ ownTools NOTIFY changed)
  Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY changed)
  Q_PROPERTY(QVariantMap colours READ colours NOTIFY changed)
  Q_PROPERTY(QVariantList projectColours READ projectColours NOTIFY changed)

 public:
  explicit Settings(QObject* parent = nullptr);

  static QString directory();
  // The guide in docs, without its pictures.
  static QString guide();
  Q_INVOKABLE static void spaceOut(QQuickTextDocument* document, qreal unit);
  Q_INVOKABLE QString path() const { return directory() + "/settings.json"; }

  QString font() const;
  void setFont(const QString& family) { set("font", family); }
  static QStringList fonts();
  qreal fontSize() const;
  void setFontSize(qreal size);
  QString theme() const { return value("theme", "system").toString(); }
  void setTheme(const QString& theme) { set("theme", theme); }
  QString keymapName() const;
  void setKeymapName(const QString& name) { set("keymap", name); }
  bool keepRunning() const { return value("keepRunning", false).toBool(); }
  void setKeepRunning(bool keep) { set("keepRunning", keep); }
  bool showProjects() const { return value("showProjects", true).toBool(); }
  void setShowProjects(bool show) { set("showProjects", show); }
  QString optionAsAlt() const { return value("optionAsAlt", "none").toString(); }
  void setOptionAsAlt(const QString& side) { set("optionAsAlt", side); }
  // Inventories as written in the settings, and as full paths.
  QStringList inventories() const;
  QStringList ansible() const;
  QJsonArray tools() const;
  QVariantList ownTools() const { return tools().toVariantList(); }

  // These return what is wrong, or nothing.
  Q_INVOKABLE QString addInventory(const QString& path);
  Q_INVOKABLE void removeInventory(int index);
  Q_INVOKABLE QString addTool(const QString& name, const QString& command);
  Q_INVOKABLE void removeTool(int index);

  // Every action with its label and its shortcuts in both modes.
  QVariantList shortcuts() const;
  Q_INVOKABLE QString menuShortcut(const QString& action) const { return keymap_.menuShortcut(action); }
  Q_INVOKABLE static QString label(const QString& action);
  // Gives an action a new shortcut and returns the label of the action that
  // had it before. A combination that types text is refused with "refused".
  Q_INVOKABLE QString setShortcut(const QString& action, int key, int modifiers);
  Q_INVOKABLE void removeShortcut(const QString& action);
  Q_INVOKABLE void resetShortcut(const QString& action);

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
  void setKeys(const QString& action, const QList<int>& sequence);

  QJsonObject values_;
  bool readable_ = true;
  Keymap keymap_;
};
