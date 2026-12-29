#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <vector>

#include <QFont>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>
#include <QtQml/qqmlregistration.h>

#include "app/cursortrail.h"
#include "app/keys.h"
#include "app/redact.h"
#include "app/session.h"
#include "app/settings.h"

class TerminalView : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Session* session READ session WRITE setSession NOTIFY sessionChanged)
  Q_PROPERTY(Settings* settings READ settings WRITE setSettings NOTIFY settingsChanged)
  Q_PROPERTY(QColor accent MEMBER accent_ WRITE setAccent NOTIFY accentChanged)
  Q_PROPERTY(int commandCount READ commandCount NOTIFY selectionChanged)
  Q_PROPERTY(int first READ first NOTIFY selectionChanged)
  Q_PROPERTY(int last READ last NOTIFY selectionChanged)
  Q_PROPERTY(bool scrolledBack READ scrolledBack NOTIFY scrolled)
  // Where the link under the pointer goes, if its text says something else.
  Q_PROPERTY(QString linkAddress READ linkAddress NOTIFY linkChanged)
  Q_PROPERTY(bool linkIsLow READ linkIsLow NOTIFY linkChanged)
  Q_PROPERTY(int matchCount READ matchCount NOTIFY found)
  // Counts from 1 down the window, and is 0 when nothing is found.
  Q_PROPERTY(int match READ match NOTIFY found)

 public:
  explicit TerminalView(QQuickItem* parent = nullptr);
  ~TerminalView() override;

  Session* session() const { return session_; }
  void setSession(Session* session);
  Settings* settings() const { return settings_; }
  void setSettings(Settings* settings);
  void setAccent(const QColor& accent);

  int commandCount() const;
  int first() const { return first_; }
  int last() const { return last_; }
  bool scrolledBack() const;
  QString linkAddress() const { return link_ && link_->named ? QString::fromStdString(link_->address) : QString(); }
  bool linkIsLow() const { return pointer_ && pointer_->y() > height() / 2; }
  int matchCount() const { return int(matches_.size()); }
  int match() const { return match_ + 1; }

  // Returns false for an action that is not about the terminal's contents.
  Q_INVOKABLE bool run(const QString& action);
  Q_INVOKABLE void showCommand(int index);
  // The text and number of output lines of every command, oldest first.
  Q_INVOKABLE QVariantList commands() const;
  // The addresses of the newest links.
  Q_INVOKABLE QVariantList links() const;
  // What would run at once if pasted, kept until it is pasted anyway.
  Q_INVOKABLE QString unsafePaste() const { return unsafe_; }
  Q_INVOKABLE void find(const QString& text, bool matchCase);
  // Down the window, or up it.
  Q_INVOKABLE void findStep(int by);
  // Away from the prompt, or back towards it.
  Q_INVOKABLE void findOlder(bool older) { findStep(newestFirst() == older ? 1 : -1); }
  Q_INVOKABLE void endFind();

 signals:
  void sessionChanged();
  void settingsChanged();
  void accentChanged();
  void selectionChanged();
  void scrolled();
  void linkChanged();
  void found();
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
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dropEvent(QDropEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void hoverEnterEvent(QHoverEvent* event) override { hoverMoveEvent(event); }
  void hoverMoveEvent(QHoverEvent* event) override;
  void hoverLeaveEvent(QHoverEvent* event) override;

 private:
  struct Scene;

  // Which rows are shown where. A line counts from the first row to show.
  struct Layout {
    std::vector<hord::Rows> groups;
    // The line at the top of the window, and how many fit.
    qint64 top = 0, lines = 0;

    qint64 length() const;
    qint64 lineOf(qint64 row) const;
    // Where the window is when nobody has scrolled.
    qint64 rest() const;
  };
  // Rows that are next to each other in the viewport and in the window.
  struct Strip {
    int y, count, line;
  };
  // What can be drawn with the viewport in one place.
  struct Pass {
    qint64 from;
    std::vector<Strip> strips;

    int lineOf(int y) const;
  };
  struct StateDeleter {
    void operator()(GhosttyRenderState state) const { ghostty_render_state_free(state); }
  };
  // The rows of one pass as they were when it was made.
  struct Copy {
    Pass pass;
    std::unique_ptr<GhosttyRenderStateImpl, StateDeleter> state;
    // The first and last column of each link, for each row.
    std::vector<std::vector<std::pair<uint16_t, uint16_t>>> links;
  };

  GhosttyTerminal handle() const;
  bool mode(GhosttyMode mode) const;
  void measure();
  void refresh();
  void hold(bool held);
  void redraw();
  // Full-screen programs always look the same.
  bool newestFirst() const;
  // Without all of it, the groups below the window can be taken together.
  Layout layout(bool all) const;
  std::vector<Pass> passes() const;
  // Copies what is to be drawn from the terminal.
  void capture();
  void findLinks(Copy& copy);
  // Finds the link to open with a click, which takes a key.
  void aim(Qt::KeyboardModifiers modifiers);
  void moveViewport(GhosttyTerminalScrollViewportTag tag, size_t row = 0) const;
  void scrollTo(qint64 line);
  void scrollBy(qint64 lines) { scrollTo(layout(true).top + lines); }
  void scrollToPrompt();
  void findAgain();
  void showMatch();
  void step(int by, bool extend);
  void choose(int first, int last);
  void leaveSelection();
  void copy(bool withCommand);
  void copyText(const QString& text);
  QString pasted(const QMimeData* data);
  void paste(const QString& text, bool sure = false);
  bool textSelected() const;
  void clearTextSelection();
  QPoint cellAt(QPointF position) const;
  std::optional<GhosttyPointCoordinate> contentAt(QPointF position) const;
  bool reportMouse(GhosttyMouseAction action, Qt::MouseButton button, QPointF position, Qt::KeyboardModifiers modifiers);
  void focusChanged(GhosttyFocusEvent event);
  void drawRows(Scene* scene, const Copy& copy, bool all, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  void drawCursor(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  // Draws what follows the cursor when it jumps.
  void drawTrail(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor);
  void findImages(Scene* scene, const Copy& copy);
  void drawImages(Scene* scene);
  // Keeps a cursor that blinks in sight while something happens.
  void showCursor();
  bool cursorShown(const GhosttyRenderStateCursor& cursor) const;
  bool cursorSolid(const GhosttyRenderStateCursor& cursor) const;
  int pixels(qreal length) const { return qRound(length * ratio_); }

  QPointer<Session> session_;
  QPointer<Settings> settings_;
  Redactor redactor_;
  QColor accent_;
  KeyEncoder keys_;
  GhosttyMouseEncoder mouseEncoder_ = nullptr;
  GhosttyMouseEvent mouseEvent_ = nullptr;
  std::vector<Copy> copies_;
  // Whether they are in the order of the text.
  bool inOrder_ = true;
  GhosttyRenderStateRowIterator rows_ = nullptr;
  GhosttyRenderStateRowCells cells_ = nullptr;
  GhosttyRenderStateImageIterator images_ = nullptr;
  // Runs while a program holds back what it draws, and ends a hold that takes
  // too long.
  QTimer hold_;
  // Passes on the size once everything that changes it has been done.
  QTimer fit_;
  // Lights up the commands that have just been copied, and fades.
  QVariantAnimation glow_;
  int glowFirst_ = -1, glowLast_ = -1;
  // Whether copies_ has a whole picture that was not drawn yet.
  bool kept_ = false;
  QTimer animation_, blink_;
  std::optional<QPointF> pointer_;
  std::optional<hord::Link> link_;
  // The address where the button went down.
  std::string pressed_;
  // When the cursor was last kept on, in seconds, and how it looks now.
  double litAt_ = 0;
  CursorLight light_;

  QFont font_;
  // The size of a character in device pixels, and in the units Qt uses.
  QSize cell_;
  qreal ratio_ = 1, cellWidth_ = 1, cellHeight_ = 1;
  int columns_ = 0, lines_ = 0;
  CursorTrail trail_;
  bool redraw_ = true;

  int first_ = -1, last_ = -1, anchor_ = -1;
  bool extending_ = false;
  bool dragging_ = false;
  bool selecting_ = false;
  GhosttyPointCoordinate dragStart_{};
  qreal wheel_ = 0;
  QString unsafe_;

  QString finding_;
  bool matchCase_ = false;
  // In the order they are in the window.
  std::vector<hord::Found> matches_;
  int match_ = -1;
  // Finds again once output has come in.
  QTimer refind_;
};
