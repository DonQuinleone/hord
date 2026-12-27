#include "app/keymap.h"

#include <algorithm>

#include <QFile>
#include <QJsonDocument>
#include <QKeySequence>

namespace {

#ifdef Q_OS_MACOS
constexpr bool kMac = true;
#else
constexpr bool kMac = false;
#endif

// Symbols already include Shift, and which ones do depends on the keyboard.
int withoutImpliedShift(int key, int modifiers) {
  const bool symbol = key > Qt::Key_Space && key < Qt::Key_Escape && !(key >= Qt::Key_A && key <= Qt::Key_Z);
  return (symbol ? modifiers & ~int(Qt::ShiftModifier) : modifiers) | key;
}

QJsonObject readSet(const QString& name) {
  QFile file(":/keymaps/" + name + ".json");
  return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

}  // namespace

const QList<Action>& Keymap::actions() {
  static const QList<Action> list = {
      {"search", "Search"},
      {"hosts", "Connect to host"},
      {"commands", "List commands"},
      {"links", "Open a link"},
      {"previous-command", "Previous command"},
      {"next-command", "Next command"},
      {"extend-previous", "Extend to previous command"},
      {"extend-next", "Extend to next command"},
      {"extend", "Extend selection"},
      {"first-command", "First command"},
      {"last-command", "Last command"},
      {"copy", "Copy output"},
      {"copy-with-command", "Copy command and output"},
      {"paste", "Paste"},
      {"command-mode", "Command mode"},
      {"terminal-mode", "Terminal mode"},
      {"new-shell", "New terminal"},
      {"new-tool", "New AI terminal"},
      {"close-terminal", "Close terminal"},
      {"split-right", "Split right"},
      {"split-down", "Split down"},
      {"go-left", "Go to the split on the left"},
      {"go-right", "Go to the split on the right"},
      {"go-up", "Go to the split above"},
      {"go-down", "Go to the split below"},
      {"bigger-split", "Bigger split"},
      {"smaller-split", "Smaller split"},
      {"zoom-split", "Zoom split"},
      {"next-terminal", "Next terminal"},
      {"previous-terminal", "Previous terminal"},
      {"new-project", "New project"},
      {"next-project", "Next project"},
      {"previous-project", "Previous project"},
      {"rename", "Rename terminal"},
      {"move-up", "Move terminal up"},
      {"move-down", "Move terminal down"},
      {"move-terminal", "Move terminal to project"},
      {"rename-project", "Rename project"},
      {"project-colour", "Project colour"},
      {"project-folder", "Folder for new terminals"},
      {"collapse-project", "Collapse or expand project"},
      {"move-project-up", "Move project up"},
      {"move-project-down", "Move project down"},
      {"close-project", "Close project"},
      {"toggle-projects", "Show or hide projects"},
      {"compact-projects", "Compact project list"},
      {"wider-projects", "Wider project list"},
      {"narrower-projects", "Narrower project list"},
      {"bigger", "Bigger text"},
      {"smaller", "Smaller text"},
      {"normal-size", "Normal text size"},
      {"page-up", "Page up"},
      {"page-down", "Page down"},
      {"half-page-up", "Half page up"},
      {"half-page-down", "Half page down"},
      {"top", "Top"},
      {"bottom", "Bottom"},
      {"theme", "Theme"},
      {"keymap", "Shortcut set"},
      {"font", "Font"},
      {"keep-running", "Keep terminals running"},
      {"refresh-hosts", "Refresh hosts"},
      {"toggle-status-bar", "Show or hide the status bar"},
      {"edit-status-bar", "Edit the status bar"},
      {"edit-macros", "Edit macros"},
      {"settings", "Settings"},
      {"settings-file", "Open settings file"},
      {"shortcuts", "Keyboard shortcuts"},
      {"guide", "Hord guide"},
      {"about", "About Hord"},
      {"full-screen", "Full screen"},
      {"minimise", "Minimise"},
      {"quit", "Quit Hord"},
      {"send-prefix", "Send Ctrl+B"},
      {"terminal-1", "Terminal 1"},
      {"terminal-2", "Terminal 2"},
      {"terminal-3", "Terminal 3"},
      {"terminal-4", "Terminal 4"},
      {"terminal-5", "Terminal 5"},
      {"terminal-6", "Terminal 6"},
      {"terminal-7", "Terminal 7"},
      {"terminal-8", "Terminal 8"},
      {"terminal-9", "Terminal 9"},
      {"project-1", "Project 1"},
      {"project-2", "Project 2"},
      {"project-3", "Project 3"},
      {"project-4", "Project 4"},
      {"project-5", "Project 5"},
      {"project-6", "Project 6"},
      {"project-7", "Project 7"},
      {"project-8", "Project 8"},
      {"project-9", "Project 9"},
  };
  return list;
}

QList<int> Keymap::parse(const QString& text, bool mac) {
  QList<int> result;
  for (const QString& chord : text.split(' ', Qt::SkipEmptyParts)) {
    int modifiers = 0;
    QString rest = chord;
    bool mod = false, found = true;
    while (found) {
      found = false;
      for (const auto& [name, flag] : {std::pair<QString, int>{"Mod+", 0},
                                       {"Shift+", Qt::ShiftModifier},
                                       {"Alt+", Qt::AltModifier},
                                       {"Ctrl+", mac ? Qt::MetaModifier : Qt::ControlModifier}}) {
        if (rest.size() > name.size() && rest.startsWith(name, Qt::CaseInsensitive)) {
          mod = mod || flag == 0;
          modifiers |= flag;
          rest.remove(0, name.size());
          found = true;
        }
      }
    }
    if (rest.size() == 1 && rest[0].isUpper() && rest == chord) modifiers |= Qt::ShiftModifier;
    if (mod && mac) modifiers |= Qt::ControlModifier;
    if (mod && !mac) {
      // Ctrl alone belongs to the program in the terminal.
      if (modifiers & Qt::ShiftModifier) modifiers |= Qt::AltModifier;
      modifiers |= Qt::ControlModifier | Qt::ShiftModifier;
    }
    const auto sequence = QKeySequence::fromString(rest, QKeySequence::PortableText);
    if (sequence.count() != 1 || sequence[0].key() == Qt::Key_unknown || sequence[0].keyboardModifiers()) return {};
    result.append(withoutImpliedShift(sequence[0].key(), modifiers));
  }
  return result;
}

QString Keymap::text(const QList<int>& sequence) {
  QStringList chords;
  for (const int combination : sequence) {
    int modifiers = combination & int(Qt::KeyboardModifierMask);
    const int key = combination & ~int(Qt::KeyboardModifierMask);
    const int mod = kMac ? int(Qt::ControlModifier) : int(Qt::ControlModifier | Qt::ShiftModifier);
    QString chord;
    if ((modifiers & mod) == mod) {
      chord = "Mod+";
      modifiers &= ~mod;
      if (!kMac && (modifiers & Qt::AltModifier)) modifiers = (modifiers & ~int(Qt::AltModifier)) | int(Qt::ShiftModifier);
    }
    if (modifiers & (kMac ? Qt::MetaModifier : Qt::ControlModifier)) chord += "Ctrl+";
    if (modifiers & Qt::AltModifier) chord += "Alt+";
    if (modifiers & Qt::ShiftModifier) chord += "Shift+";
    chords.append(chord + QKeySequence(key).toString(QKeySequence::PortableText));
  }
  return chords.join(' ');
}

int Keymap::combination(const QKeyEvent& event) {
  int key = event.key();
  if (key == Qt::Key_Enter) key = Qt::Key_Return;
  const int modifiers = int(event.modifiers()) & int(Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
  return withoutImpliedShift(key, modifiers);
}

void Keymap::layer(const QJsonObject& modes) {
  for (const auto& [name, mode] : {std::pair<QString, Mode>{"terminal", TerminalMode}, {"command", CommandMode}}) {
    const QJsonObject keys = modes[name].toObject();
    for (auto it = keys.begin(); it != keys.end(); ++it) {
      QString text = it.key();
      if (text.startsWith("mac:") || text.startsWith("linux:")) {
        if (text.startsWith("mac:") != kMac) continue;
        text = text.mid(text.indexOf(':') + 1);
      }
      const auto sequence = parse(text, kMac);
      const QString action = it.value().toString();
      const bool known = action.startsWith(kMacroPrefix) || std::any_of(actions().begin(), actions().end(), [&](const Action& a) { return action == a.id; });
      if (sequence.isEmpty() || (!known && !it.value().isNull())) {
        problems_.append(it.key());
      } else if (known) {
        keys_[mode].insert(sequence, action);
      } else {
        keys_[mode].remove(sequence);
      }
    }
  }
}

void Keymap::load(const QString& set, const QJsonObject& overrides) {
  keys_[0].clear();
  keys_[1].clear();
  typed_.clear();
  problems_.clear();
  layer(readSet("standard"));
  if (set != "standard") layer(readSet(set));
  layer(overrides);
}

Keymap::Match Keymap::press(const QKeyEvent& event, Mode mode) {
  switch (event.key()) {
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Alt:
    case Qt::Key_Meta:
    case Qt::Key_AltGr:
    case Qt::Key_CapsLock:
      return {{}, !typed_.isEmpty()};
  }
  typed_.append(combination(event));
  const QList<int> typed = typed_;
  // Window shortcuts work in command mode too.
  for (const Mode m : {mode, TerminalMode}) {
    if (const auto it = keys_[m].constFind(typed); it != keys_[m].constEnd()) {
      typed_.clear();
      return {it.value(), false};
    }
  }
  for (const Mode m : {mode, TerminalMode}) {
    for (auto it = keys_[m].keyBegin(); it != keys_[m].keyEnd(); ++it) {
      if (it->size() > typed.size() && it->first(typed.size()) == typed) return {{}, true};
    }
  }
  typed_.clear();
  // A key that ends no sequence is swallowed with the prefix, as tmux does.
  return {{}, typed.size() > 1};
}

bool Keymap::claims(const QKeyEvent& event) const {
  if (!typed_.isEmpty()) return true;
  const int key = combination(event);
  for (const auto& keys : keys_) {
    for (auto it = keys.keyBegin(); it != keys.keyEnd(); ++it) {
      if (it->first() == key) return true;
    }
  }
  return false;
}

QList<QList<int>> Keymap::sequences(const QString& action) const { return keys_[TerminalMode].keys(action); }

QString Keymap::menuShortcut(const QString& action) const {
  QString best;
  for (const auto& sequence : sequences(action)) {
    const auto text = QKeySequence(sequence[0]).toString(QKeySequence::PortableText);
    if (sequence.size() == 1 && (best.isEmpty() || text.size() < best.size() || (text.size() == best.size() && text < best))) best = text;
  }
  return best;
}

QStringList Keymap::shortcuts(const QString& action, Mode mode) const {
  QStringList result;
  for (auto it = keys_[mode].begin(); it != keys_[mode].end(); ++it) {
    if (it.value() != action) continue;
    QStringList parts;
    for (const int key : it.key()) {
      const int plain = key & ~int(Qt::ShiftModifier);
      const bool letter = plain >= Qt::Key_A && plain <= Qt::Key_Z;
      // Single keys are shown as they are typed: k, or K with Shift.
      const auto text = QKeySequence(key).toString(QKeySequence::NativeText);
      parts.append(!letter ? text : key == plain ? QString(QChar(plain)).toLower() : QString(QChar(plain)));
    }
    result.append(parts.join(' '));
  }
  std::sort(result.begin(), result.end(), [](const QString& a, const QString& b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
  return result;
}

QString Keymap::shortcut(const QString& action, Mode mode) const { return shortcuts(action, mode).value(0); }
