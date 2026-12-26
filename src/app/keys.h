#pragma once

#include <QByteArray>
#include <QKeyEvent>

#include <ghostty/vt.h>

// Turns key presses into the bytes a program expects.
class KeyEncoder {
 public:
  KeyEncoder();
  ~KeyEncoder();
  KeyEncoder(const KeyEncoder&) = delete;
  KeyEncoder& operator=(const KeyEncoder&) = delete;

  QByteArray encode(GhosttyTerminal terminal, const QKeyEvent& event, bool release, const QString& optionAsAlt);
  static GhosttyMods modifiers(Qt::KeyboardModifiers modifiers);

 private:
  GhosttyKeyEncoder encoder_ = nullptr;
  GhosttyKeyEvent event_ = nullptr;
};
