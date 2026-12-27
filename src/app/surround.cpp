#include "app/surround.h"

void Surround::componentComplete() {
  if (glass_) {
    auto format = window_->format();
    format.setAlphaBufferSize(8);
    window_->setFormat(format);
  }
#ifdef Q_OS_MACOS
  if (glass_) {
    window_->setFlags(window_->flags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
    const auto measure = [this] {
      const qreal height = window_->safeAreaMargins().top();
      if (height == titleBar_) return;
      titleBar_ = height;
      emit titleBarChanged();
    };
    connect(window_, &QWindow::safeAreaMarginsChanged, this, measure);
    connect(window_, &QWindow::windowStateChanged, this, measure);
  }
  // This comes before the system makes the window, so that it never shows
  // in other colours.
  connect(window_, &QWindow::visibleChanged, this, &Surround::dress);
  connect(settings_, &Settings::changed, this, &Surround::dress);
#endif
}

#ifndef Q_OS_MACOS
void Surround::dress() {}
#endif
