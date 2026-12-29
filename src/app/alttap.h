#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

// Notices Alt pressed and let go on its own, which shows a hidden menu bar.
class AltTap : public QObject {
  Q_OBJECT
  QML_ELEMENT

 public:
  explicit AltTap(QObject* parent = nullptr);

 signals:
  void tapped();

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  bool alone_ = false;
};
