#include "app/surround.h"

#import <AppKit/AppKit.h>
#include <QGuiApplication>
#include <dlfcn.h>

namespace {

constexpr int kBlur = 20;

// macOS has no public way to blur what is behind a window without also tinting
// it. Other terminals call this too. Without it there is no blur.
void blurBehind(NSWindow* window, int radius) {
  using Connection = int (*)();
  using Blur = int (*)(int connection, long window, int radius);
  static const auto connection = reinterpret_cast<Connection>(dlsym(RTLD_DEFAULT, "CGSMainConnectionID"));
  static const auto blur = reinterpret_cast<Blur>(dlsym(RTLD_DEFAULT, "CGSSetWindowBackgroundBlurRadius"));
  if (connection && blur && window.windowNumber > 0) blur(connection(), window.windowNumber, radius);
}

}  // namespace

void Surround::dress() {
  if (!window_ || !settings_ || !window_->isVisible() || QGuiApplication::platformName() != "cocoa") return;
  NSWindow* window = ((__bridge NSView*)reinterpret_cast<void*>(window_->winId())).window;
  if (!window) return;
  const bool dark = settings_->colourTheme().terminal.dark;
  const bool clear = glass_ && settings_->transparency() > 0, blur = clear && settings_->blur();
  const auto ground = settings_->colours()[glass_ ? "panel" : "ground"].value<QColor>();
  const Look look{window.windowNumber, dark, clear, blur, ground.rgb()};
  if (std::exchange(look_, look) == look) return;
  window.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
  window.titlebarAppearsTransparent = YES;
  // A window without any background loses its shadow.
  window.backgroundColor = clear ? [NSColor colorWithWhite:1 alpha:0.001]
                                 : [NSColor colorWithSRGBRed:ground.redF() green:ground.greenF() blue:ground.blueF() alpha:1];
  if (glass_) blurBehind(window, blur ? kBlur : 0);
}
