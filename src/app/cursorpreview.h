#pragma once

#include <chrono>

#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "app/cursortrail.h"
#include "app/settings.h"

// A few lines of a terminal where the cursor moves about, to show how it looks
// with the settings as they are.
class CursorPreview : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Settings* settings READ settings WRITE setSettings NOTIFY settingsChanged)
  Q_PROPERTY(qreal cellWidth READ cellWidth NOTIFY measured)
  Q_PROPERTY(qreal cellHeight READ cellHeight NOTIFY measured)
  Q_PROPERTY(qreal padding READ padding CONSTANT)
  Q_PROPERTY(QStringList lines READ lines CONSTANT)
  Q_PROPERTY(QColor ink READ ink NOTIFY measured)
  // How much of the last line has been typed so far.
  Q_PROPERTY(int typed READ typed NOTIFY moved)

 public:
  explicit CursorPreview(QQuickItem* parent = nullptr);
  Settings* settings() const { return settings_; }
  void setSettings(Settings* settings);
  qreal cellWidth() const { return cell_.width(); }
  qreal cellHeight() const { return cell_.height(); }
  qreal padding() const;
  QStringList lines() const;
  QColor ink() const;
  int typed() const;

 signals:
  void settingsChanged();
  void measured();
  void moved();

 protected:
  QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData*) override;

 private:
  void measure();
  void tick();

  QPointer<Settings> settings_;
  QSizeF cell_{8, 16};
  QTimer frames_;
  CursorTrail trail_;
  std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
  int stop_ = -1;
  double now_ = 0, litAt_ = 0;
};
