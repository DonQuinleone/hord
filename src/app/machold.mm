#include "app/hold.h"

#import <AppKit/AppKit.h>

std::optional<Hold::Press> Hold::nativePress() {
  NSEvent* event = NSApp.currentEvent;
  if (event.type != NSEventTypeKeyDown) return {};
  const auto held = NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption;
  return Press{event.keyCode, (event.modifierFlags & held) != 0, static_cast<bool>(event.isARepeat)};
}

bool Hold::nativelyDown(int key) {
  const auto state = kCGEventSourceStateCombinedSessionState;
  const auto held = kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate;
  return CGEventSourceKeyState(state, static_cast<CGKeyCode>(key)) && (CGEventSourceFlagsState(state) & held);
}
