#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include <QFont>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "app/keys.h"
#include "app/session.h"
#include "app/settings.h"

class TerminalView : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Session* session READ session WRITE setSession NOTIFY sessionChanged)
  Q_PROPERTY(Settings* settings READ settings WRITE setSettings NOTIFY settingsChanged)
  Q_PROPERTY(QColor accent MEMBER accent_ WRITE setAccent NOTIFY accentChanged)
  Q_PROPERTY(bool commandMode READ commandMode NOTIFY selectionChanged)
  Q_PROPERTY(int commandCount READ commandCount NOTIFY selectionChanged)
  Q_PROPERTY(int first READ first NOTIFY selectionChanged)
  Q_PROPERTY(int last READ last NOTIFY selectionChanged)
  Q_PROPERTY(bool scrolledBack READ scrolledBack NOTIFY scrolled)

 public:
  explicit TerminalView(QQuickItem* parent = nullptr);
  ~TerminalView() override;

  Session* session() const { return session_; }
  void setSession(Session* session);
  Settings* settings() const { return settings_; }
  void setSettings(Settings* settings);
  void setAccent(const QColor& accent);

  bool commandMode() const { return commandMode_; }
  int commandCount() const;
  int first() const { return first_; }
  int last() const { return last_; }
  bool scrolledBack() const;

  // Returns false for an action that is not about the terminal's contents.
  Q_INVOKABLE bool run(const QString& action);
  Q_INVOKABLE void showCommand(int index);
  // The text and number of output lines of every command, oldest first.
  Q_INVOKABLE QVariantList commands() const;

 signals:
  void sessionChanged();
  void settingsChanged();
  void accentChanged();
  void selectionChanged();
  void scrolled();
  void action(const QString& id);
  void message(const QString& text);

 protected:
  QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData*) override;
  void geometryChange(const QRectF& now, const QRectF& before) override;
  void itemChange(ItemChange change, const ItemChangeData& data) override;
  bool event(QEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void keyReleaseEvent(QKeyEvent* event) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

 private:
  struct Scene;

  GhosttyTerminal handle() const;
  bool mode(GhosttyMode mode) const;
  void measure();
  void refresh();
  void redraw();
  qint64 viewportTop() const;
  void scrollBy(qint64 rows);
  void scrollToRow(size_t row);
  void scrollToEnd();
  void step(int by, bool extend);
  void choose(int first, int last);
  void leaveSelection();
  void copy(bool withCommand);
  void copyText(const QString& text);
  void paste(bool sure = false);
  bool textSelected() const;
  void clearTextSelection();
  QPoint cellAt(QPointF position) const;
  bool reportMouse(GhosttyMouseAction action, Qt::MouseButton button, QPointF position, Qt::KeyboardModifiers modifiers);
  void focusChanged(GhosttyFocusEvent event);
  void drawRows(Scene* scene, bool all, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  void drawCursor(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  // Draws what follows the cursor when it jumps.
  void drawTrail(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  void drawImages(Scene* scene);
  // Keeps a cursor that blinks in sight while something happens.
  void showCursor();
  bool cursorShown(const GhosttyRenderStateCursor& cursor) const;
  bool cursorSolid(const GhosttyRenderStateCursor& cursor) const;
  int pixels(qreal length) const { return qRound(length * ratio_); }

  QPointer<Session> session_;
  QPointer<Settings> settings_;
  QColor accent_;
  KeyEncoder keys_;
  GhosttyMouseEncoder mouseEncoder_ = nullptr;
  GhosttyMouseEvent mouseEvent_ = nullptr;
  GhosttyRenderState state_ = nullptr;
  GhosttyRenderStateRowIterator rows_ = nullptr;
  GhosttyRenderStateRowCells cells_ = nullptr;
  GhosttyRenderStateImageIterator images_ = nullptr;
  QTimer animation_, blink_;
  bool blinkedOff_ = false;

  QFont font_;
  // The size of a character in device pixels, and in the units Qt uses.
  QSize cell_;
  qreal ratio_ = 1, cellWidth_ = 1, cellHeight_ = 1;
  int columns_ = 0, lines_ = 0;
  // The end of the trail in device pixels, and when it last moved.
  std::optional<QPointF> tail_;
  std::chrono::steady_clock::time_point tailMoved_;
  bool trailing_ = false;
  bool redraw_ = true;

  bool commandMode_ = false;
  int first_ = -1, last_ = -1, anchor_ = -1;
  bool extending_ = false;
  bool dragging_ = false;
  bool selecting_ = false;
  GhosttyPointCoordinate dragStart_{};
  qreal wheel_ = 0;
};
