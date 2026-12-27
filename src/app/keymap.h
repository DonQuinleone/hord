#pragma once

#include <QHash>
#include <QJsonObject>
#include <QKeyEvent>
#include <QStringList>

struct Action {
  const char* id;
  const char* label;
};

// The action for a macro is this and its name.
inline const QString kMacroPrefix = QStringLiteral("macro:");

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
  // Whether press() would act on this key or wait for another.
  bool claims(const QKeyEvent& event) const;

  // Shortest first.
  QStringList shortcuts(const QString& action, Mode mode) const;
  QString shortcut(const QString& action, Mode mode = TerminalMode) const;
  // The same in Qt's portable form, for menus. Empty for keys pressed in turn.
  QString menuShortcut(const QString& action) const;
  QList<QList<int>> sequences(const QString& action) const;
  QString action(const QList<int>& sequence) const { return keys_[TerminalMode].value(sequence); }
  QStringList problems() const { return problems_; }

  // An empty list means the text is not a valid shortcut on this system.
  static QList<int> parse(const QString& text, bool mac);
  static int combination(const QKeyEvent& event);
  // The opposite of parse, for this system.
  static QString text(const QList<int>& sequence);

 private:
  void layer(const QJsonObject& modes);
  QHash<QList<int>, QString> keys_[2];
  QList<int> typed_;
  QStringList problems_;
};
