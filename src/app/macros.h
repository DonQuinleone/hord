#pragma once

#include <QtQml/qqmlregistration.h>

#include "app/secret.h"
#include "app/shell.h"
#include "app/workspace.h"

// Runs the macros in the settings.
class Macros : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Settings* settings MEMBER settings_ REQUIRED)
  Q_PROPERTY(Workspace* workspace MEMBER workspace_ REQUIRED)

 public:
  explicit Macros(QObject* parent = nullptr);

  Q_INVOKABLE void run(const QString& name);

 signals:
  void message(const QString& text);

 private:
  void finish(const Macro& macro, Session* session, const ShellResult& result);

  Settings* settings_ = nullptr;
  Workspace* workspace_ = nullptr;
  SecretClipboard secret_;
};
