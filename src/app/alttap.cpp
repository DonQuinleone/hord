#include "app/alttap.h"

#include <QGuiApplication>
#include <QKeyEvent>

AltTap::AltTap(QObject* parent) : QObject(parent) { qApp->installEventFilter(this); }

bool AltTap::eventFilter(QObject*, QEvent* event) {
  switch (event->type()) {
    case QEvent::KeyPress: {
      const auto* key = static_cast<QKeyEvent*>(event);
      const auto others = key->modifiers() & ~(Qt::AltModifier | Qt::KeypadModifier);
      if (key->key() != Qt::Key_Alt) alone_ = false;
      else if (!key->isAutoRepeat()) alone_ = others == Qt::NoModifier;
      break;
    }
    case QEvent::KeyRelease: {
      const auto* key = static_cast<QKeyEvent*>(event);
      if (key->key() != Qt::Key_Alt || key->isAutoRepeat() || !alone_) break;
      alone_ = false;
      emit tapped();
      break;
    }
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
    case QEvent::FocusOut:
    case QEvent::WindowDeactivate:
      alone_ = false;
      break;
    default:
      break;
  }
  return false;
}
