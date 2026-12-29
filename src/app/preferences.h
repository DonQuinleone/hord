#pragma once

#include <functional>
#include <optional>

#include <QObject>
#include <QStringList>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class Settings;
class Workspace;

// Everything the settings window shows. macOS draws it with its own controls,
// in macsettings.mm, and SettingsWindow.qml draws it elsewhere.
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
    // Asks for a file or folder instead of text.
    bool path = false;
  };
  // One kind of row that can be added to a list.
  struct Way {
    QString id, title;
    QList<Field> fields = {};
  };
  enum Kind {
    Switch,
    Choice,     // one of a few options
    Picker,     // one of many options, with a search
    Number,
    Button,
    List,       // rows that can be added and removed
    Shortcuts,  // the table of shortcuts
    Preview,    // shows the settings above it at work
  };
  Q_ENUM(Kind)
  struct Item {
    QString id, title = {};
    Kind kind;
    std::function<QVariant()> get = {};
    std::function<void(const QVariant&)> set = {};
    std::function<QList<Option>()> options = {};
    // Shows an option without choosing it. An empty value ends that.
    std::function<void(const QString&)> preview = {};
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
    const char* symbol;
    QList<Item> items;
  };

  Preferences(Settings* settings, Workspace* workspace, QObject* parent = nullptr);
  ~Preferences() override;

  const QList<Page>& all() const { return pages_; }
  Settings* settings() const { return settings_; }

  // Shows a page in the system's own kind of settings window, or returns false
  // where there is none.
  Q_INVOKABLE bool show(const QString& page);
  // Whether that window is in front and has dealt with a menu action.
  Q_INVOKABLE bool takes(const QString& action);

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
  Q_INVOKABLE bool applies(const QString& id) const;

 signals:
  void changed();

 private:
  QVariantList described() const;
  const Item* find(const QString& id) const;
  // Puts the shortcuts themselves in the names of the settings about them.
  void nameHolds();

  Settings* settings_;
  QList<Page> pages_;
  // The native window, when there is one.
  void* window_ = nullptr;
};
