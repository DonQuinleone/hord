#pragma once

#include <QHash>
#include <QJsonObject>
#include <QKeyEvent>
#include <QStringList>

struct Action {
  const char* id;
  const char* label;
};

// Turns key presses into actions. A set is the standard keys with a named
// layer on top, then the user's own.
class Keymap {
 public:
  enum Mode { TerminalMode, CommandMode };

  static QStringList sets() { return {"standard", "vim", "emacs", "tmux"}; }
  static const QList<Action>& actions();

  void load(const QString& set, const QJsonObject& overrides);

  struct Match {
    QString action;
    bool pending = false;
  };
  Match press(const QKeyEvent& event, Mode mode);
  void reset() { typed_.clear(); }

  QString shortcut(const QString& action, Mode mode = TerminalMode) const;
  QStringList problems() const { return problems_; }

  // An empty list means the text is not a valid shortcut on this system.
  static QList<int> parse(const QString& text, bool mac);
  static int combination(const QKeyEvent& event);

 private:
  void layer(const QJsonObject& modes);
  QHash<QList<int>, QString> keys_[2];
  QList<int> typed_;
  QStringList problems_;
};
