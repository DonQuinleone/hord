#pragma once

#include <functional>
#include <optional>

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class Settings;
class Workspace;

// Everything the settings window shows. SettingsWindow.qml draws it.
class Preferences : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QVariantList pages READ described CONSTANT)

 public:
  struct Option {
    QString value, label;
    QString icon = {};
  };
  struct Row {
    QString name, detail;
    QString icon = {};
    // What add was given for it, to start changing it from.
    QStringList values = {};
    std::optional<bool> on = {};
  };
  struct Field {
    QString title;
  };
  // One kind of row that can be added to a list.
  struct Way {
    QString id, title;
    QList<Field> fields = {};
    // Its one field takes a path, which can be picked as well as typed.
    bool path = false;
  };
  enum Kind {
    Switch,
    Choice,     // one of a few options
    Looks,      // light, dark or whichever the system has, as pictures
    Picker,     // one of many options, with a search
    Number,
    Button,
    List,       // rows that can be added and removed
    Shortcuts,  // the table of shortcuts
  };
  Q_ENUM(Kind)
  struct Item {
    QString id, title = {};
    Kind kind;
    // The tab of its page that it is on.
    QString tab = {};
    // Goes on the same line as the one before it.
    bool beside = false;
    std::function<QVariant()> get = {};
    std::function<void(const QVariant&)> set = {};
    std::function<QList<Option>()> options = {};
    double least = 0, most = 0, step = 1;
    std::function<QList<Row>()> rows = {};
    QList<Field> fields = {};
    // A list with several kinds of row asks which first, and passes its id as
    // the first value. A list with options adds one of those instead.
    std::function<QList<Way>()> ways = {};
    // Returns what is wrong, or nothing.
    std::function<QString(const QStringList&)> add = {};
    std::function<void(int)> remove = {};
    // Takes the same values as add.
    std::function<QString(int, const QStringList&)> change = {};
    std::function<void(int, bool)> enable = {};
    // Moves a row to where another one is.
    std::function<void(int, int)> move = {};
    // Whether it applies at the moment. Without this it always does.
    std::function<bool()> applies = {};
  };
  struct Page {
    QString id, title;
    QList<Item> items;
    QList<Option> tabs = {};
    // Shows the window in small beneath it, as the settings have it.
    bool preview = false;
  };

  Preferences(Settings* settings, Workspace* workspace, QObject* parent = nullptr);

  const QList<Page>& all() const { return pages_; }
  Settings* settings() const { return settings_; }

  Q_INVOKABLE QVariant value(const QString& id) const;
  Q_INVOKABLE void set(const QString& id, const QVariant& value);
  Q_INVOKABLE QVariantList options(const QString& id) const;
  Q_INVOKABLE QVariantList rows(const QString& id) const;
  Q_INVOKABLE QVariantList ways(const QString& id) const;
  Q_INVOKABLE QString add(const QString& id, const QStringList& values);
  Q_INVOKABLE void remove(const QString& id, int row);
  Q_INVOKABLE QString change(const QString& id, int row, const QStringList& values);
  Q_INVOKABLE void enable(const QString& id, int row, bool on);
  Q_INVOKABLE void move(const QString& id, int from, int to);
  // A picked file or folder as someone would type it, with ~ for home.
  Q_INVOKABLE static QString homeRelative(const QUrl& url);
  Q_INVOKABLE bool applies(const QString& id) const;

 signals:
  void changed();

 private:
  QVariantList described() const;
  const Item* find(const QString& id) const;

  Settings* settings_;
  QList<Page> pages_;
};
