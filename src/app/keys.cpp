#include "app/keys.h"

#include <algorithm>
#include <iterator>

namespace {

GhosttyKey physicalKey(const QKeyEvent& event) {
  const int key = event.key();
  const bool keypad = event.modifiers() & Qt::KeypadModifier;
  if (key >= Qt::Key_A && key <= Qt::Key_Z) return static_cast<GhosttyKey>(GHOSTTY_KEY_A + (key - Qt::Key_A));
  if (key >= Qt::Key_0 && key <= Qt::Key_9) {
    return static_cast<GhosttyKey>((keypad ? GHOSTTY_KEY_NUMPAD_0 : GHOSTTY_KEY_DIGIT_0) + (key - Qt::Key_0));
  }
  if (key >= Qt::Key_F1 && key <= Qt::Key_F25) return static_cast<GhosttyKey>(GHOSTTY_KEY_F1 + (key - Qt::Key_F1));
  switch (key) {
    case Qt::Key_Return: return GHOSTTY_KEY_ENTER;
    case Qt::Key_Enter: return GHOSTTY_KEY_NUMPAD_ENTER;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return GHOSTTY_KEY_TAB;
    case Qt::Key_Backspace: return GHOSTTY_KEY_BACKSPACE;
    case Qt::Key_Escape: return GHOSTTY_KEY_ESCAPE;
    case Qt::Key_Space: return GHOSTTY_KEY_SPACE;
    case Qt::Key_Up: return GHOSTTY_KEY_ARROW_UP;
    case Qt::Key_Down: return GHOSTTY_KEY_ARROW_DOWN;
    case Qt::Key_Left: return GHOSTTY_KEY_ARROW_LEFT;
    case Qt::Key_Right: return GHOSTTY_KEY_ARROW_RIGHT;
    case Qt::Key_Home: return GHOSTTY_KEY_HOME;
    case Qt::Key_End: return GHOSTTY_KEY_END;
    case Qt::Key_PageUp: return GHOSTTY_KEY_PAGE_UP;
    case Qt::Key_PageDown: return GHOSTTY_KEY_PAGE_DOWN;
    case Qt::Key_Insert: return GHOSTTY_KEY_INSERT;
    case Qt::Key_Delete: return GHOSTTY_KEY_DELETE;
    case Qt::Key_Minus: return keypad ? GHOSTTY_KEY_NUMPAD_SUBTRACT : GHOSTTY_KEY_MINUS;
    case Qt::Key_Plus: return keypad ? GHOSTTY_KEY_NUMPAD_ADD : GHOSTTY_KEY_EQUAL;
    case Qt::Key_Asterisk: return keypad ? GHOSTTY_KEY_NUMPAD_MULTIPLY : GHOSTTY_KEY_DIGIT_8;
    case Qt::Key_Slash: return keypad ? GHOSTTY_KEY_NUMPAD_DIVIDE : GHOSTTY_KEY_SLASH;
    case Qt::Key_Period: return keypad ? GHOSTTY_KEY_NUMPAD_DECIMAL : GHOSTTY_KEY_PERIOD;
    case Qt::Key_Equal: return GHOSTTY_KEY_EQUAL;
    case Qt::Key_Comma: return GHOSTTY_KEY_COMMA;
    case Qt::Key_Semicolon: return GHOSTTY_KEY_SEMICOLON;
    case Qt::Key_Apostrophe: return GHOSTTY_KEY_QUOTE;
    case Qt::Key_BracketLeft: return GHOSTTY_KEY_BRACKET_LEFT;
    case Qt::Key_BracketRight: return GHOSTTY_KEY_BRACKET_RIGHT;
    case Qt::Key_Backslash: return GHOSTTY_KEY_BACKSLASH;
    case Qt::Key_QuoteLeft: return GHOSTTY_KEY_BACKQUOTE;
    case Qt::Key_Shift: return GHOSTTY_KEY_SHIFT_LEFT;
    case Qt::Key_Alt: return GHOSTTY_KEY_ALT_LEFT;
#ifdef Q_OS_MACOS
    case Qt::Key_Control: return GHOSTTY_KEY_META_LEFT;
    case Qt::Key_Meta: return GHOSTTY_KEY_CONTROL_LEFT;
#else
    case Qt::Key_Control: return GHOSTTY_KEY_CONTROL_LEFT;
    case Qt::Key_Meta: return GHOSTTY_KEY_META_LEFT;
#endif
    default: return GHOSTTY_KEY_UNIDENTIFIED;
  }
}

// Qt names a shifted key by its symbol, but programs expect the key itself.
int shiftedDigit(const QKeyEvent& event) {
  const int key = event.key();
  if (!(event.modifiers() & Qt::ShiftModifier) || (key >= Qt::Key_0 && key <= Qt::Key_9) || key <= Qt::Key_Space || key >= Qt::Key_Escape) return 0;
#ifdef Q_OS_MACOS
  static constexpr int codes[] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
  const auto code = static_cast<int>(event.nativeVirtualKey());
#else
  static constexpr int codes[] = {19, 10, 11, 12, 13, 14, 15, 16, 17, 18};
  const auto code = static_cast<int>(event.nativeScanCode());
#endif
  const auto* found = std::find(std::begin(codes), std::end(codes), code);
  return found == std::end(codes) ? 0 : '0' + static_cast<int>(found - std::begin(codes));
}

#ifdef Q_OS_MACOS
constexpr quint32 kLeftOption = 0x20;
constexpr quint32 kRightOption = 0x40;
#endif

}  // namespace

KeyEncoder::KeyEncoder() {
  ghostty_key_encoder_new(nullptr, &encoder_);
  ghostty_key_event_new(nullptr, &event_);
}

KeyEncoder::~KeyEncoder() {
  ghostty_key_event_free(event_);
  ghostty_key_encoder_free(encoder_);
}

GhosttyMods KeyEncoder::modifiers(Qt::KeyboardModifiers m) {
  GhosttyMods mods = 0;
  if (m & Qt::ShiftModifier) mods |= GHOSTTY_MODS_SHIFT;
  if (m & Qt::AltModifier) mods |= GHOSTTY_MODS_ALT;
#ifdef Q_OS_MACOS
  if (m & Qt::ControlModifier) mods |= GHOSTTY_MODS_SUPER;
  if (m & Qt::MetaModifier) mods |= GHOSTTY_MODS_CTRL;
#else
  if (m & Qt::ControlModifier) mods |= GHOSTTY_MODS_CTRL;
  if (m & Qt::MetaModifier) mods |= GHOSTTY_MODS_SUPER;
#endif
  return mods;
}

QByteArray KeyEncoder::encode(GhosttyTerminal terminal, const QKeyEvent& event, bool release, const QString& optionAsAlt) {
  auto mods = modifiers(event.modifiers());
  // Shells do not know Cmd or the Windows key, and some complain about them.
  // Programs that do, such as Neovim, turn on the kitty keyboard protocol.
  uint8_t kitty = 0;
  ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_KITTY_KEYBOARD_FLAGS, &kitty);
  if ((mods & GHOSTTY_MODS_SUPER) && !kitty) return {};
  const int key = event.key();
  uint32_t unshifted = 0;
  if (key >= Qt::Key_A && key <= Qt::Key_Z) unshifted = static_cast<uint32_t>(key - Qt::Key_A + 'a');
  else if (const int digit = shiftedDigit(event); digit) unshifted = static_cast<uint32_t>(digit);
  else if (key >= Qt::Key_Space && key < Qt::Key_Escape) unshifted = QChar::toLower(static_cast<char32_t>(key));

  QString text = event.text();
  GhosttyMods consumed = 0;
#ifdef Q_OS_MACOS
  bool alt = mods & GHOSTTY_MODS_ALT;
  if (alt) {
    const auto native = event.nativeModifiers();
    alt = optionAsAlt == "both" || (optionAsAlt == "left" && (native & kLeftOption)) || (optionAsAlt == "right" && (native & kRightOption));
    // Otherwise Option types a symbol, such as # on a British keyboard.
    if (!alt && !text.isEmpty() && text[0].isPrint()) consumed |= GHOSTTY_MODS_ALT;
  }
  const bool macAlt = alt;
#else
  Q_UNUSED(optionAsAlt);
  const bool macAlt = false;
#endif
  const bool bare = text.isEmpty() || !text[0].isPrint() || (mods & GHOSTTY_MODS_CTRL) || macAlt;
  if (bare) {
    text.clear();
    if (unshifted) {
      text = QChar(unshifted);
      if (mods & GHOSTTY_MODS_SHIFT) text = text.toUpper();
    }
  }
  if ((mods & GHOSTTY_MODS_SHIFT) && !text.isEmpty() && key != Qt::Key_Space) consumed |= GHOSTTY_MODS_SHIFT;

  const QByteArray utf8 = text.toUtf8();
  ghostty_key_event_set_action(event_, release ? GHOSTTY_KEY_ACTION_RELEASE
                                               : event.isAutoRepeat() ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
  const int digit = shiftedDigit(event);
  ghostty_key_event_set_key(event_, digit ? static_cast<GhosttyKey>(GHOSTTY_KEY_DIGIT_0 + (digit - '0')) : physicalKey(event));
  ghostty_key_event_set_mods(event_, mods);
  ghostty_key_event_set_consumed_mods(event_, consumed);
  ghostty_key_event_set_utf8(event_, {reinterpret_cast<const uint8_t*>(utf8.constData()), static_cast<size_t>(utf8.size())});
  ghostty_key_event_set_unshifted_codepoint(event_, unshifted);

  ghostty_key_encoder_set_from_terminal(encoder_, terminal);
#ifdef Q_OS_MACOS
  const GhosttyOptionAsAlt option = alt ? GHOSTTY_OPTION_AS_ALT_TRUE : GHOSTTY_OPTION_AS_ALT_FALSE;
  ghostty_key_encoder_set(encoder_, GHOSTTY_KEY_ENCODER_OPT_MACOS_OPTION_AS_ALT, &option);
#endif
  uint8_t bytes[128];
  size_t length = 0;
  if (ghostty_key_encoder_encode(encoder_, event_, bytes, sizeof bytes, &length) != GHOSTTY_SUCCESS) return {};
  return {reinterpret_cast<const char*>(bytes), static_cast<qsizetype>(length)};
}
