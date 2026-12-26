#pragma once

#include <memory>

#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTimer>

#include "app/window.h"

// Keeps an open window up to date with the source it was built from.
class Development : public QObject {
  Q_OBJECT

 public:
  Development(Settings& settings, Workspace& workspace, Switcher& switcher);
  ~Development() override;

  bool open(const QVariantMap& properties);
  QQuickWindow* window() const { return shown_.window.get(); }
  // Starts the latest build in place of this one. The terminals carry on.
  void restart();

 protected:
  bool eventFilter(QObject* object, QEvent* event) override;

 private:
  struct Shown {
    std::unique_ptr<QQmlEngine> engine;
    std::unique_ptr<QQuickWindow> window;
  };

  Shown load(const QVariantMap& properties);
  void look();
  void reload();
  void build();
  void say(const QString& text) { emit workspace_.message(text); }

  Settings& settings_;
  Workspace& workspace_;
  Switcher& switcher_;
  Shown shown_;
  QTimer poll_;
  QProcess builder_;
  size_t live_ = 0, compiled_ = 0;
  bool reloading_ = false;
};
