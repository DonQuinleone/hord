#pragma once

#include <optional>

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "app/settings.h"

// Makes the shortcuts that close and quit wait for a second press, or until
// they have been held down for a moment, so that a slip does nothing.
class Hold : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Settings* settings MEMBER settings_ REQUIRED)
  // What the last press was for. It stays a while after the keys are let go, so
  // that there is time to read what to do.
  Q_PROPERTY(QString action READ action NOTIFY changed)
  Q_PROPERTY(bool holding READ holding NOTIFY changed)
  Q_PROPERTY(bool twice READ twice NOTIFY changed)
  Q_PROPERTY(int time READ time CONSTANT)

 public:
  explicit Hold(QObject* parent = nullptr);

  QString action() const { return action_; }
  bool holding() const { return finish_.isActive(); }
  bool twice() const { return twice_; }
  static int time() { return 1000; }

  // Whether an action has to wait. Only a shortcut waits, and a key that is
  // held down acts once however long it is held, or not at all when it is to
  // be pressed twice.
  Q_INVOKABLE bool takes(const QString& action);

 signals:
  void changed();
  void held(const QString& action);

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  struct Press {
    int key = 0;
    bool shortcut = false;
    bool repeated = false;
  };
  std::optional<Press> press() const;
  void letGo();

#ifdef Q_OS_MACOS
  // macOS keeps the release of a key from the app while Command is down, and
  // the shortcuts of a menu from Qt.
  static std::optional<Press> nativePress();
  static bool nativelyDown(int key);
  QTimer look_;
#endif
  Settings* settings_ = nullptr;
  QString action_;
  std::optional<Press> press_;
  int key_ = 0;
  bool twice_ = false;
  QTimer finish_, forget_, again_;
};
