#pragma once

#include <tuple>

#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

#include "app/settings.h"

// Puts what the system draws around a window in the colours of the theme.
class Surround : public QObject, public QQmlParserStatus {
  Q_OBJECT
  QML_ELEMENT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(QQuickWindow* window MEMBER window_ REQUIRED)
  Q_PROPERTY(Settings* settings MEMBER settings_ REQUIRED)
  // For a window that can be seen through. It paints its own title bar, as
  // high as this says, so that the whole of it looks the same.
  Q_PROPERTY(bool glass MEMBER glass_)
  Q_PROPERTY(qreal titleBar READ titleBar NOTIFY titleBarChanged)

 public:
  using QObject::QObject;
  void classBegin() override {}
  void componentComplete() override;
  qreal titleBar() const { return titleBar_; }

 signals:
  void titleBarChanged();

 private:
  void dress();

  QPointer<QQuickWindow> window_;
  QPointer<Settings> settings_;
  bool glass_ = false;
  // The system's number for the window, whether it is dark, clear and blurred,
  // and its background: what dress() last did.
  using Look = std::tuple<long, bool, bool, bool, QRgb>;
  Look look_;
  qreal titleBar_ = 0;
};
