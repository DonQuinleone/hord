#include "app/hold.h"

#include <algorithm>

#include <QGuiApplication>
#include <QKeyEvent>
#include <QStyleHints>


namespace {

constexpr int kReadFor = 2000;
// A key is slower to press twice than a mouse button.
constexpr int kLeastAgain = 600;

bool native() { return QGuiApplication::platformName() == "cocoa"; }

bool isModifier(int key) {
  return key == Qt::Key_Control || key == Qt::Key_Meta || key == Qt::Key_Alt || key == Qt::Key_Shift || key == Qt::Key_AltGr;
}

}  // namespace

Hold::Hold(QObject* parent) : QObject(parent) {
  finish_.setSingleShot(true);
  finish_.setInterval(time());
  connect(&finish_, &QTimer::timeout, this, [this] {
    const auto action = std::exchange(action_, {});
    emit changed();
    emit held(action);
  });
  again_.setSingleShot(true);
  forget_.setSingleShot(true);
  forget_.setInterval(kReadFor);
  connect(&forget_, &QTimer::timeout, this, [this] {
    action_.clear();
    emit changed();
  });
#ifdef Q_OS_MACOS
  look_.setInterval(20);
  connect(&look_, &QTimer::timeout, this, [this] {
    if (!holding() || !nativelyDown(key_)) letGo();
  });
#endif
  if (!native()) qApp->installEventFilter(this);
  connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
    if (state != Qt::ApplicationActive) letGo();
  });
}

std::optional<Hold::Press> Hold::press() const {
#ifdef Q_OS_MACOS
  if (native()) return nativePress();
#endif
  return press_;
}

bool Hold::takes(const QString& action) {
  const auto now = press();
  if (!now || !now->shortcut) return false;
  if (now->repeated || holding()) return true;
  const auto way = action == "quit" ? settings_->closeHord() : settings_->closeTerminal();
  if (way == "double") {
    if (again_.isActive() && action_ == action && key_ == now->key) {
      again_.stop();
      forget_.stop();
      action_.clear();
      emit changed();
      return false;
    }
    key_ = now->key;
    action_ = action;
    twice_ = true;
    again_.start(std::max(QGuiApplication::styleHints()->mouseDoubleClickInterval(), kLeastAgain));
    forget_.start();
    emit changed();
    return true;
  }
  if (way != "hold") return false;
  key_ = now->key;
  action_ = action;
  twice_ = false;
  again_.stop();
  forget_.stop();
  finish_.start();
#ifdef Q_OS_MACOS
  if (native()) look_.start();
#endif
  emit changed();
  return true;
}

void Hold::letGo() {
#ifdef Q_OS_MACOS
  look_.stop();
#endif
  if (!holding()) return;
  finish_.stop();
  forget_.start();
  emit changed();
}

bool Hold::eventFilter(QObject*, QEvent* event) {
  if (event->type() == QEvent::KeyPress) {
    const auto* key = static_cast<QKeyEvent*>(event);
    const bool shortcut = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (!isModifier(key->key())) press_ = {key->key(), shortcut, key->isAutoRepeat()};
  } else if (event->type() == QEvent::KeyRelease) {
    const auto* key = static_cast<QKeyEvent*>(event);
    if (key->isAutoRepeat()) return false;
    if (press_ && press_->key == key->key()) press_.reset();
    if (key->key() == key_ || isModifier(key->key())) letGo();
  }
  return false;
}
