#include "app/terminalview.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <QAccessible>
#include <QClipboard>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QSGTextNode>
#include <QTextLayout>
#include <QWheelEvent>

#include "app/switcher.h"

namespace {

constexpr qreal kPadding = 8;
constexpr qreal kBar = 8;
constexpr int kLinesPerNotch = 3;

QColor colour(GhosttyColorRgb c) { return QColor(c.r, c.g, c.b); }

QColor blend(const QColor& a, const QColor& b, qreal amount) {
  return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                          a.blueF() + (b.blueF() - a.blueF()) * amount);
}

int lineCountOf(const hord::Terminal& terminal, size_t command) {
  const auto output = terminal.output(command);
  return output.empty() ? 0 : int(std::count(output.begin(), output.end(), '\n')) + 1;
}

void clear(QSGNode* node) {
  while (auto* child = node->firstChild()) {
    node->removeChildNode(child);
    delete child;
  }
}

QImage readImage(GhosttyKittyGraphics graphics, uint32_t id) {
  const auto image = ghostty_kitty_graphics_image(graphics, id);
  if (!image) return {};
  uint32_t width = 0, height = 0;
  GhosttyKittyImageFormat format{};
  GhosttyString pixels{};
  ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH, &width);
  ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT, &height);
  ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT, &format);
  ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS, &pixels);
  const auto from = [&](int channels, QImage::Format target) {
    if (!width || !height || pixels.len < size_t(width) * height * channels) return QImage();
    return QImage(pixels.ptr, int(width), int(height), qsizetype(width) * channels, target).copy();
  };
  switch (format) {
    case GHOSTTY_KITTY_IMAGE_FORMAT_RGB: return from(3, QImage::Format_RGB888);
    case GHOSTTY_KITTY_IMAGE_FORMAT_RGBA: return from(4, QImage::Format_RGBA8888);
    case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY: return from(1, QImage::Format_Grayscale8);
    case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY_ALPHA: {
      if (pixels.len < size_t(width) * height * 2) return {};
      QImage out(int(width), int(height), QImage::Format_RGBA8888);
      for (uint32_t y = 0; y < height; ++y) {
        auto* line = out.scanLine(int(y));
        for (uint32_t x = 0; x < width; ++x) {
          const auto* p = pixels.ptr + (size_t(y) * width + x) * 2;
          line[x * 4] = line[x * 4 + 1] = line[x * 4 + 2] = p[0];
          line[x * 4 + 3] = p[1];
        }
      }
      return out;
    }
    default: return {};
  }
}

}  // namespace

// Transform nodes throughout: the software renderer forgets the position of
// anything added later to a plain QSGNode.
struct TerminalView::Scene : QSGTransformNode {
  struct Row {
    QSGNode* back = new QSGTransformNode;
    QSGNode* text = new QSGTransformNode;
  };
  struct Texture {
    uint64_t generation = 0;
    std::shared_ptr<QSGTexture> texture;
  };

  Scene() {
    for (auto* layer : {behind, backs, below, texts, above, cursor}) appendChildNode(layer);
  }
  void setRows(size_t count) {
    while (rows.size() > count) {
      for (auto* node : {rows.back().back, rows.back().text}) {
        node->parent()->removeChildNode(node);
        delete node;
      }
      rows.pop_back();
    }
    while (rows.size() < count) {
      rows.emplace_back();
      backs->appendChildNode(rows.back().back);
      texts->appendChildNode(rows.back().text);
    }
  }

  QSGNode* behind = new QSGTransformNode;
  QSGNode* backs = new QSGTransformNode;
  QSGNode* below = new QSGTransformNode;
  QSGNode* texts = new QSGTransformNode;
  QSGNode* above = new QSGTransformNode;
  QSGNode* cursor = new QSGTransformNode;
  std::vector<Row> rows;
  QHash<uint32_t, Texture> textures;
  int cursorRow = -1;
};

TerminalView::TerminalView(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  setFlag(ItemAcceptsInputMethod);
  setAcceptedMouseButtons(Qt::AllButtons);
  setActiveFocusOnTab(true);
  setCursor(Qt::IBeamCursor);
  ghostty_mouse_encoder_new(nullptr, &mouseEncoder_);
  ghostty_mouse_event_new(nullptr, &mouseEvent_);
  ghostty_render_state_new(nullptr, &state_);
  ghostty_render_state_row_iterator_new(nullptr, &rows_);
  ghostty_render_state_row_cells_new(nullptr, &cells_);
  ghostty_render_state_image_iterator_new(nullptr, &images_);
  animation_.setSingleShot(true);
  connect(&animation_, &QTimer::timeout, this, &QQuickItem::update);
}

TerminalView::~TerminalView() {
  ghostty_render_state_image_iterator_free(images_);
  ghostty_render_state_row_cells_free(cells_);
  ghostty_render_state_row_iterator_free(rows_);
  ghostty_render_state_free(state_);
  ghostty_mouse_event_free(mouseEvent_);
  ghostty_mouse_encoder_free(mouseEncoder_);
}

GhosttyTerminal TerminalView::handle() const {
  return session_ && session_->terminal() ? session_->terminal()->handle() : nullptr;
}

bool TerminalView::mode(GhosttyMode mode) const {
  GhosttyTerminalModeConfig config{mode, false};
  return handle() && ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_MODE, &config) == GHOSTTY_SUCCESS && config.value;
}

void TerminalView::setSession(Session* session) {
  if (session == session_) return;
  if (session_) disconnect(session_, nullptr, this, nullptr);
  leaveSelection();
  session_ = session;
  if (session) {
    connect(session, &Session::updated, this, &TerminalView::refresh);
    connect(session, &Session::replaced, this, [this] {
      leaveSelection();
      redraw();
    });
  }
  measure();
  redraw();
  emit sessionChanged();
  emit selectionChanged();
}

void TerminalView::setSettings(Settings* settings) {
  if (settings == settings_) return;
  if (settings_) disconnect(settings_, nullptr, this, nullptr);
  settings_ = settings;
  if (settings) connect(settings, &Settings::changed, this, &TerminalView::measure);
  measure();
  emit settingsChanged();
}

void TerminalView::setAccent(const QColor& accent) {
  if (accent == accent_) return;
  accent_ = accent;
  redraw();
  emit accentChanged();
}

void TerminalView::measure() {
  if (!settings_ || !window()) return;
  const qreal ratio = window()->effectiveDevicePixelRatio();
  font_ = QFont(settings_->font());
  font_.setPixelSize(std::max(1, qRound(settings_->fontSize())));
  font_.setKerning(false);
  font_.setFeature("liga", 0);
  font_.setFeature("calt", 0);
  font_.setHintingPreference(QFont::PreferNoHinting);
  const QFontMetricsF metrics(font_);
  const qreal advance = metrics.horizontalAdvance('M');
  cellWidth_ = std::max(1.0, std::round(advance * ratio)) / ratio;
  cellHeight_ = std::max(1.0, std::ceil((metrics.ascent() + metrics.descent()) * ratio)) / ratio;
  ascent_ = std::round(metrics.ascent() * ratio) / ratio;
  // Keep every character on the grid, whatever the font's exact width.
  font_.setLetterSpacing(QFont::AbsoluteSpacing, cellWidth_ - advance);

  columns_ = std::clamp(int((width() - 2 * kPadding - kBar) / cellWidth_), 2, 2000);
  lines_ = std::clamp(int((height() - 2 * kPadding) / cellHeight_), 1, 1000);
  if (session_ && width() > 0 && height() > 0) {
    session_->resize({static_cast<uint16_t>(columns_), static_cast<uint16_t>(lines_),
                      static_cast<uint32_t>(qRound(cellWidth_ * ratio)), static_cast<uint32_t>(qRound(cellHeight_ * ratio))});
  }
  redraw();
}

void TerminalView::redraw() {
  redraw_ = true;
  update();
}

void TerminalView::refresh() {
  if (first_ >= 0) {
    redraw_ = true;
    emit selectionChanged();
  }
  emit scrolled();
  update();
}

void TerminalView::geometryChange(const QRectF& now, const QRectF& before) {
  QQuickItem::geometryChange(now, before);
  if (now.size() != before.size()) measure();
}

void TerminalView::itemChange(ItemChange change, const ItemChangeData& data) {
  QQuickItem::itemChange(change, data);
  if ((change == ItemSceneChange && data.window) || change == ItemDevicePixelRatioHasChanged) measure();
}

int TerminalView::commandCount() const { return handle() ? int(session_->terminal()->commandCount()) : 0; }

bool TerminalView::scrolledBack() const {
  bool active = true;
  if (handle()) ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_VIEWPORT_ACTIVE, &active);
  return !active;
}

qint64 TerminalView::viewportTop() const {
  GhosttyTerminalScrollbar bar{};
  if (handle()) ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);
  return qint64(bar.offset);
}

void TerminalView::scrollBy(qint64 rows) {
  if (!handle()) return;
  GhosttyTerminalScrollViewport to{};
  to.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
  to.value.delta = static_cast<intptr_t>(rows);
  ghostty_terminal_scroll_viewport(handle(), to);
  redraw();
  emit scrolled();
}

void TerminalView::scrollToRow(size_t row) {
  if (!handle()) return;
  GhosttyTerminalScrollViewport to{};
  to.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
  to.value.row = row;
  ghostty_terminal_scroll_viewport(handle(), to);
  redraw();
  emit scrolled();
}

void TerminalView::scrollToEnd() {
  if (!handle() || !scrolledBack()) return;
  GhosttyTerminalScrollViewport to{};
  to.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
  ghostty_terminal_scroll_viewport(handle(), to);
  redraw();
  emit scrolled();
}

void TerminalView::choose(int first, int last) {
  const int count = commandCount();
  if (count == 0) return;
  first_ = std::clamp(first, 0, count - 1);
  last_ = std::clamp(last, first_, count - 1);
  clearTextSelection();
  const auto& terminal = *session_->terminal();
  const auto list = terminal.commands();
  // Show the end being moved, with its command line at the top if the whole
  // of it does not fit.
  const auto focus = size_t(extending_ && anchor_ == first_ ? last_ : first_);
  GhosttyTerminalScrollbar bar{};
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);
  const size_t top = list[focus].row, end = terminal.endRow(focus);
  if (top < bar.offset || end - top >= bar.len) {
    scrollToRow(top);
  } else if (end > bar.offset + bar.len) {
    scrollToRow(end - bar.len);
  }
  if (QAccessible::isActive()) {
    QAccessibleAnnouncementEvent spoken(this, QString::fromStdString(list[focus].text) + ", " + lineCount(lineCountOf(terminal, focus)));
    QAccessible::updateAccessibility(&spoken);
  }
  redraw();
  emit selectionChanged();
}

void TerminalView::showCommand(int index) {
  extending_ = false;
  anchor_ = index;
  choose(index, index);
}

void TerminalView::step(int by, bool extend) {
  const int count = commandCount();
  if (count == 0) return;
  if (first_ < 0) return showCommand(count - 1);
  if (!extend && !extending_) return showCommand(by < 0 ? first_ + by : last_ + by);
  if (!extending_) {
    extending_ = true;
    anchor_ = by < 0 ? last_ : first_;
  }
  const int moving = std::clamp((anchor_ == first_ ? last_ : first_) + by, 0, count - 1);
  choose(std::min(anchor_, moving), std::max(anchor_, moving));
}

void TerminalView::leaveSelection() {
  commandMode_ = false;
  extending_ = false;
  first_ = last_ = anchor_ = -1;
  if (settings_) settings_->keymap().reset();
  redraw();
  emit selectionChanged();
}

QVariantList TerminalView::commands() const {
  QVariantList result;
  if (!handle()) return result;
  const auto& terminal = *session_->terminal();
  const auto list = terminal.commands();
  for (size_t i = 0; i < list.size(); ++i) {
    result.append(QVariantMap{{"text", QString::fromStdString(list[i].text)}, {"lines", lineCountOf(terminal, i)}});
  }
  return result;
}

void TerminalView::copyText(const QString& text) {
  if (text.isEmpty()) return emit message(tr("Nothing to copy"));
  QGuiApplication::clipboard()->setText(text);
  emit message(tr("%1 copied").arg(lineCount(int(text.count('\n')) + 1)));
}

bool TerminalView::textSelected() const {
  GhosttySelection selection{};
  return handle() && ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
}

void TerminalView::clearTextSelection() {
  if (handle() && textSelected()) ghostty_terminal_set(handle(), GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
}

void TerminalView::copy(bool withCommand) {
  if (!handle()) return;
  const auto& terminal = *session_->terminal();
  if (textSelected()) return copyText(QString::fromStdString(terminal.selectedText()));
  const int count = commandCount();
  const int first = first_ < 0 ? count - 1 : std::min(first_, count - 1), last = first_ < 0 ? first : std::min(last_, count - 1);
  if (first < 0) return emit message(tr("Nothing to copy"));
  QStringList parts;
  for (int i = first; i <= last; ++i) {
    // Several outputs run together are no use without their commands.
    const auto part = QString::fromStdString(terminal.output(size_t(i), withCommand || first != last));
    if (!part.isEmpty()) parts.append(part);
  }
  copyText(parts.join('\n'));
  if (commandMode_ && first_ >= 0) {
    leaveSelection();
    scrollToEnd();
  }
}

void TerminalView::paste(bool sure) {
  auto text = QGuiApplication::clipboard()->text().toUtf8();
  if (!session_ || text.isEmpty()) return;
  // Without bracketed paste, each line would run as it arrives.
  if (!sure && !mode(GHOSTTY_MODE_BRACKETED_PASTE) && !ghostty_paste_is_safe(text.constData(), size_t(text.size()))) return emit action("confirm-paste");
  QByteArray out(text.size() + 16, Qt::Uninitialized);
  size_t written = 0;
  if (ghostty_paste_encode(text.data(), size_t(text.size()), mode(GHOSTTY_MODE_BRACKETED_PASTE), reinterpret_cast<uint8_t*>(out.data()),
                           size_t(out.size()), &written) != GHOSTTY_SUCCESS) {
    return;
  }
  out.truncate(qsizetype(written));
  leaveSelection();
  scrollToEnd();
  session_->send(out);
}

bool TerminalView::run(const QString& id) {
  if (id == "previous-command") step(-1, false);
  else if (id == "next-command") step(1, false);
  else if (id == "extend-previous") step(-1, true);
  else if (id == "extend-next") step(1, true);
  else if (id == "extend") {
    if (first_ < 0) step(-1, false);
    extending_ = !extending_;
    anchor_ = first_;
    if (!extending_) choose(first_, first_);
  } else if (id == "first-command" || id == "last-command") {
    const int target = id == "first-command" ? 0 : commandCount() - 1;
    if (extending_) choose(std::min(anchor_, target), std::max(anchor_, target));
    else showCommand(target);
  } else if (id == "copy") copy(false);
  else if (id == "copy-with-command") copy(true);
  else if (id == "paste") paste();
  else if (id == "paste-anyway") paste(true);
  else if (id == "command-mode") {
    commandMode_ = true;
    if (first_ < 0 && commandCount() > 0) showCommand(commandCount() - 1);
    emit selectionChanged();
  } else if (id == "terminal-mode") {
    leaveSelection();
    clearTextSelection();
    scrollToEnd();
  } else if (id == "page-up") scrollBy(-std::max(1, lines_ - 1));
  else if (id == "page-down") scrollBy(std::max(1, lines_ - 1));
  else if (id == "half-page-up") scrollBy(-std::max(1, lines_ / 2));
  else if (id == "half-page-down") scrollBy(std::max(1, lines_ / 2));
  else if (id == "top") scrollToRow(0);
  else if (id == "bottom") scrollToEnd();
  else if (id == "send-prefix") {
    if (session_) session_->send("\x02");
  } else return false;
  return true;
}

bool TerminalView::event(QEvent* event) {
  if (event->type() == QEvent::ShortcutOverride) {
#ifdef Q_OS_MACOS
    // Cmd belongs to the menus and to macOS, apart from Hord's own shortcuts.
    const auto* key = static_cast<QKeyEvent*>(event);
    if (settings_ && (key->modifiers() & Qt::ControlModifier) && !settings_->keymap().claims(*key)) {
      event->ignore();
      return false;
    }
#endif
    event->accept();
    return true;
  }
  return QQuickItem::event(event);
}

void TerminalView::keyPressEvent(QKeyEvent* event) {
  event->accept();
  if (!settings_) return;
  // Without a mode, a jump is left by typing or with Escape.
  if (!commandMode_ && first_ >= 0 && event->key() == Qt::Key_Escape) return void(run("terminal-mode"));
  const auto match = settings_->keymap().press(*event, commandMode_ ? Keymap::CommandMode : Keymap::TerminalMode);
  if (!match.action.isEmpty()) {
    if (!run(match.action)) emit action(match.action);
    return;
  }
  if (match.pending || commandMode_ || !session_) return;
  if (session_->ended()) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) session_->send("\r");
    return;
  }
  if (!handle()) return;
  const auto bytes = keys_.encode(handle(), *event, false, settings_->optionAsAlt());
  if (bytes.isEmpty()) return;
  if (first_ >= 0) leaveSelection();
  clearTextSelection();
  scrollToEnd();
  emit message({});
  session_->send(bytes);
}

void TerminalView::keyReleaseEvent(QKeyEvent* event) {
  event->accept();
  if (commandMode_ || !handle() || event->isAutoRepeat()) return;
  const auto bytes = keys_.encode(handle(), *event, true, settings_->optionAsAlt());
  if (!bytes.isEmpty()) session_->report(bytes);
}

void TerminalView::inputMethodEvent(QInputMethodEvent* event) {
  if (!commandMode_ && session_ && !event->commitString().isEmpty()) {
    leaveSelection();
    scrollToEnd();
    session_->send(event->commitString().toUtf8());
  }
  event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const {
  if (query == Qt::ImEnabled) return true;
  if (query == Qt::ImCursorRectangle && handle()) {
    uint16_t x = 0, y = 0;
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
    return QRectF(kPadding + kBar + x * cellWidth_, kPadding + y * cellHeight_, cellWidth_, cellHeight_);
  }
  return QQuickItem::inputMethodQuery(query);
}

void TerminalView::focusChanged(GhosttyFocusEvent event) {
  redraw();
  if (!session_ || !mode(GHOSTTY_MODE_FOCUS_EVENT)) return;
  uint8_t bytes[8];
  size_t length = 0;
  if (ghostty_focus_encode(event, bytes, sizeof bytes, &length) == GHOSTTY_SUCCESS) {
    session_->report({reinterpret_cast<const char*>(bytes), qsizetype(length)});
  }
}

void TerminalView::focusInEvent(QFocusEvent*) { focusChanged(GHOSTTY_FOCUS_GAINED); }
void TerminalView::focusOutEvent(QFocusEvent*) { focusChanged(GHOSTTY_FOCUS_LOST); }

QPoint TerminalView::cellAt(QPointF position) const {
  return {std::clamp(int((position.x() - kPadding - kBar) / cellWidth_), 0, std::max(0, columns_ - 1)),
          std::clamp(int((position.y() - kPadding) / cellHeight_), 0, std::max(0, lines_ - 1))};
}

bool TerminalView::reportMouse(GhosttyMouseAction action, Qt::MouseButton button, QPointF position, Qt::KeyboardModifiers modifiers) {
  bool tracking = false;
  if (!handle() || (modifiers & Qt::ShiftModifier)) return false;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
  if (!tracking) return false;
  const qreal ratio = window()->effectiveDevicePixelRatio();
  ghostty_mouse_encoder_set_from_terminal(mouseEncoder_, handle());
  GhosttyMouseEncoderSize size{};
  size.size = sizeof size;
  size.screen_width = uint32_t(columns_ * cellWidth_ * ratio);
  size.screen_height = uint32_t(lines_ * cellHeight_ * ratio);
  size.cell_width = uint32_t(qRound(cellWidth_ * ratio));
  size.cell_height = uint32_t(qRound(cellHeight_ * ratio));
  ghostty_mouse_encoder_set(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
  const bool pressed = button != Qt::NoButton && action != GHOSTTY_MOUSE_ACTION_RELEASE;
  ghostty_mouse_encoder_set(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &pressed);
  ghostty_mouse_event_set_action(mouseEvent_, action);
  switch (button) {
    case Qt::LeftButton: ghostty_mouse_event_set_button(mouseEvent_, GHOSTTY_MOUSE_BUTTON_LEFT); break;
    case Qt::RightButton: ghostty_mouse_event_set_button(mouseEvent_, GHOSTTY_MOUSE_BUTTON_RIGHT); break;
    case Qt::MiddleButton: ghostty_mouse_event_set_button(mouseEvent_, GHOSTTY_MOUSE_BUTTON_MIDDLE); break;
    case Qt::BackButton: ghostty_mouse_event_set_button(mouseEvent_, GHOSTTY_MOUSE_BUTTON_FOUR); break;
    case Qt::ForwardButton: ghostty_mouse_event_set_button(mouseEvent_, GHOSTTY_MOUSE_BUTTON_FIVE); break;
    default: ghostty_mouse_event_clear_button(mouseEvent_); break;
  }
  ghostty_mouse_event_set_mods(mouseEvent_, KeyEncoder::modifiers(modifiers));
  ghostty_mouse_event_set_position(mouseEvent_, {float((position.x() - kPadding - kBar) * ratio), float((position.y() - kPadding) * ratio)});
  uint8_t bytes[64];
  size_t length = 0;
  if (ghostty_mouse_encoder_encode(mouseEncoder_, mouseEvent_, bytes, sizeof bytes, &length) == GHOSTTY_SUCCESS && length) {
    session_->report({reinterpret_cast<const char*>(bytes), qsizetype(length)});
  }
  return true;
}

void TerminalView::mousePressEvent(QMouseEvent* event) {
  forceActiveFocus(Qt::MouseFocusReason);
  if (reportMouse(GHOSTTY_MOUSE_ACTION_PRESS, event->button(), event->position(), event->modifiers())) return;
  if (event->button() != Qt::LeftButton) return;
  clearTextSelection();
  dragging_ = true;
  const auto cell = cellAt(event->position());
  dragStart_ = {uint16_t(cell.x()), uint32_t(cell.y()) + uint32_t(viewportTop())};
  redraw();
}

void TerminalView::mouseMoveEvent(QMouseEvent* event) {
  if (!dragging_) {
    const auto buttons = event->buttons();
    const auto held = buttons & Qt::LeftButton ? Qt::LeftButton : buttons & Qt::RightButton ? Qt::RightButton : buttons & Qt::MiddleButton ? Qt::MiddleButton : Qt::NoButton;
    reportMouse(GHOSTTY_MOUSE_ACTION_MOTION, held, event->position(), event->modifiers());
    return;
  }
  if (!handle()) return;
  if (event->position().y() < 0) scrollBy(-1);
  if (event->position().y() > height()) scrollBy(1);
  const auto end = cellAt(event->position());
  GhosttySelection selection{};
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = dragStart_;
  if (ghostty_terminal_grid_ref(handle(), point, &selection.start) != GHOSTTY_SUCCESS) return;
  point.tag = GHOSTTY_POINT_TAG_VIEWPORT;
  point.value.coordinate = {uint16_t(end.x()), uint32_t(end.y())};
  if (ghostty_terminal_grid_ref(handle(), point, &selection.end) != GHOSTTY_SUCCESS) return;
  ghostty_terminal_set(handle(), GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
  redraw();
}

void TerminalView::mouseReleaseEvent(QMouseEvent* event) {
  if (!dragging_) reportMouse(GHOSTTY_MOUSE_ACTION_RELEASE, event->button(), event->position(), event->modifiers());
  dragging_ = false;
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent* event) {
  if (reportMouse(GHOSTTY_MOUSE_ACTION_PRESS, event->button(), event->position(), event->modifiers()) || !handle()) return;
  const auto cell = cellAt(event->position());
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_VIEWPORT;
  point.value.coordinate = {uint16_t(cell.x()), uint32_t(cell.y())};
  GhosttyTerminalSelectWordOptions word{};
  word.size = sizeof word;
  GhosttySelection selection{};
  if (ghostty_terminal_grid_ref(handle(), point, &word.ref) != GHOSTTY_SUCCESS) return;
  if (ghostty_terminal_select_word(handle(), &word, &selection) != GHOSTTY_SUCCESS) return;
  ghostty_terminal_set(handle(), GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
  redraw();
}

void TerminalView::wheelEvent(QWheelEvent* event) {
  wheel_ += event->pixelDelta().isNull() ? event->angleDelta().y() / 120.0 * kLinesPerNotch : event->pixelDelta().y() / cellHeight_;
  const int rows = int(wheel_);
  wheel_ -= rows;
  if (!rows || !handle()) return;
  bool tracking = false;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
  GhosttyTerminalScreen screen{};
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
  if (tracking && !(event->modifiers() & Qt::ShiftModifier)) {
    for (int i = 0; i < std::abs(rows); ++i) {
      reportMouse(GHOSTTY_MOUSE_ACTION_PRESS, rows > 0 ? Qt::BackButton : Qt::ForwardButton, event->position(), event->modifiers());
    }
  } else if (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE) {
    // Pagers without mouse support expect the arrow keys.
    QKeyEvent key(QEvent::KeyPress, rows > 0 ? Qt::Key_Up : Qt::Key_Down, Qt::NoModifier);
    session_->report(keys_.encode(handle(), key, false, {}).repeated(std::abs(rows)));
  } else {
    scrollBy(-rows);
  }
}

void TerminalView::drawImages(Scene* scene) {
  clear(scene->behind);
  clear(scene->below);
  clear(scene->above);
  GhosttyKittyGraphics graphics = nullptr;
  if (ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS || !graphics) return;
  if (ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &images_) != GHOSTTY_SUCCESS) return;

  struct Placed {
    GhosttyImageLayer layer;
    int32_t z;
    QRectF target, source;
    std::shared_ptr<QSGTexture> texture;
  };
  std::vector<Placed> placed;
  QHash<uint32_t, Scene::Texture> used;
  const qreal ratio = window()->effectiveDevicePixelRatio();
  while (ghostty_render_state_image_iterator_next(images_)) {
    const auto get = [this]<typename T>(GhosttyRenderStateImageData key, T value) {
      ghostty_render_state_image_get(images_, key, &value);
      return value;
    };
    if (get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL, GhosttyImageProtocol{}) != GHOSTTY_IMAGE_PROTOCOL_KITTY) continue;
    const auto id = get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID, uint32_t{});
    const auto generation = get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION, uint64_t{});
    auto texture = used.value(id);
    if (!texture.texture) texture = scene->textures.value(id);
    if (!texture.texture || texture.generation != generation) {
      const auto image = readImage(graphics, id);
      if (image.isNull()) continue;
      texture = {generation, std::shared_ptr<QSGTexture>(window()->createTextureFromImage(image))};
    }
    used.insert(id, texture);
    const auto pixels = [&](GhosttyRenderStateImageData key) { return get(key, uint32_t{}) / ratio; };
    const QRectF target(
        kPadding + kBar + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL, int32_t{}) * cellWidth_ + pixels(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X),
        kPadding + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW, int32_t{}) * cellHeight_ + pixels(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y),
        pixels(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH), pixels(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT));
    const QRectF source(get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X, uint32_t{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y, uint32_t{}),
                        get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH, uint32_t{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT, uint32_t{}));
    placed.push_back({get(GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER, GhosttyImageLayer{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_Z, int32_t{}), target, source, texture.texture});
  }
  std::stable_sort(placed.begin(), placed.end(), [](const Placed& a, const Placed& b) { return a.z < b.z; });
  for (const auto& image : placed) {
    auto* node = window()->createImageNode();
    node->setTexture(image.texture.get());
    node->setOwnsTexture(false);
    node->setFiltering(QSGTexture::Linear);
    node->setRect(image.target);
    node->setSourceRect(image.source);
    auto* layer = image.layer == GHOSTTY_IMAGE_LAYER_ABOVE_TEXT ? scene->above : image.layer == GHOSTTY_IMAGE_LAYER_BELOW_TEXT ? scene->below : scene->behind;
    layer->appendChildNode(node);
  }
  scene->textures = used;
}

QSGNode* TerminalView::updatePaintNode(QSGNode* node, UpdatePaintNodeData*) {
  auto* scene = static_cast<Scene*>(node);
  if (!handle() || !settings_) {
    delete scene;
    return nullptr;
  }
  if (!scene) {
    scene = new Scene;
    redraw_ = true;
  }

  GhosttyKittyGraphics graphics = nullptr;
  if (ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) == GHOSTTY_SUCCESS && graphics) {
    using namespace std::chrono;
    const auto now = uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    uint64_t next = 0;
    if (ghostty_kitty_graphics_animation_tick(graphics, now, &next) == GHOSTTY_SUCCESS) {
      const int delay = int(std::clamp<int64_t>(int64_t(next) - int64_t(now), 8, 60000));
      QMetaObject::invokeMethod(this, [this, delay] { animation_.start(delay); }, Qt::QueuedConnection);
    }
  }

  ghostty_render_state_update(state_, handle());
  uint16_t columns = 0, lines = 0;
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_COLS, &columns);
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_ROWS, &lines);
  GhosttyRenderStateColors theme{};
  theme.size = sizeof theme;
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_COLORS, &theme);
  GhosttyRenderStateCursor cursor{};
  cursor.size = sizeof cursor;
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor);
  GhosttyRenderStateDirty dirty{};
  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirty);
  const bool all = redraw_ || dirty == GHOSTTY_RENDER_STATE_DIRTY_FULL || scene->rows.size() != lines;
  redraw_ = false;
  scene->setRows(lines);

  const QColor ground = colour(theme.background), ink = colour(theme.foreground);
  const QColor band(settings_->colours()["block"].toString());
  const QColor marked = blend(ground, ink, 0.35);
  const bool cursorShown = cursor.visible && cursor.viewport_has_value && !session_->ended();
  const int cursorRow = cursorShown ? cursor.viewport_y : -1;
  const bool solid = cursorShown && hasActiveFocus() && !commandMode_ && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK;

  qint64 bandTop = -1, bandEnd = -1, offset = 0;
  std::vector<hord::Command> chosen;
  if (first_ >= 0) {
    const auto& terminal = *session_->terminal();
    const auto list = terminal.commands();
    if (size_t(last_) < list.size()) {
      GhosttyTerminalScrollbar bar{};
      ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);
      offset = qint64(bar.offset);
      bandTop = qint64(list[size_t(first_)].row) - offset;
      bandEnd = qint64(terminal.endRow(size_t(last_))) - offset;
      chosen.assign(list.begin() + first_, list.begin() + last_ + 1);
    }
  }

  ghostty_render_state_get(state_, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rows_);
  for (int y = 0; ghostty_render_state_row_iterator_next(rows_) && y < lines; ++y) {
    bool rowDirty = false;
    ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_DIRTY, &rowDirty);
    if (!all && !rowDirty && y != cursorRow && y != scene->cursorRow) continue;
    const bool clean = false;
    ghostty_render_state_row_set(rows_, GHOSTTY_RENDER_STATE_ROW_OPT_DIRTY, &clean);

    auto& row = scene->rows[size_t(y)];
    clear(row.back);
    clear(row.text);
    const qreal top = kPadding + y * cellHeight_, left = kPadding + kBar;
    const auto fill = [&](const QRectF& rect, const QColor& fillColour) {
      auto* box = window()->createRectangleNode();
      box->setRect(rect);
      box->setColor(fillColour);
      row.back->appendChildNode(box);
    };
    if (y >= bandTop && y < bandEnd) {
      fill({0, top, width(), cellHeight_}, band);
      fill({0, top, kBar, cellHeight_}, accent_);
    }

    // The first column of a chosen command's own text on this row.
    int boldFrom = columns;
    for (const auto& command : chosen) {
      if (offset + y == command.typed.y) boldFrom = command.typed.x;
      else if (offset + y > command.typed.y && offset + y <= command.lastRow) boldFrom = 0;
    }

    GhosttyRenderStateRowSelection selection{};
    selection.size = sizeof selection;
    const bool hasSelection = ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;

    QSGTextNode* textNode = nullptr;
    QString run;
    QList<QTextLayout::FormatRange> formats;
    int runStart = 0;
    const auto flush = [&] {
      if (!run.trimmed().isEmpty() || !formats.isEmpty()) {
        QTextLayout layout(run, font_);
        QTextOption option;
        option.setWrapMode(QTextOption::NoWrap);
        option.setFlags(QTextOption::IncludeTrailingSpaces);
        layout.setTextOption(option);
        layout.setFormats(formats);
        layout.beginLayout();
        auto line = layout.createLine();
        line.setLineWidth(1e6);
        layout.endLayout();
        if (!textNode) {
          textNode = window()->createTextNode();
          textNode->setColor(ink);
          textNode->setRenderType(QSGTextNode::QtRendering);
          row.text->appendChildNode(textNode);
        }
        textNode->addTextLayout({left + runStart * cellWidth_, top + ascent_ - line.ascent()}, &layout);
      }
      run.clear();
      formats.clear();
    };

    QColor backColour;
    int backStart = 0;
    const auto flushBack = [&](int until) {
      if (backColour.isValid()) fill({left + backStart * cellWidth_, top, (until - backStart) * cellWidth_, cellHeight_}, backColour);
    };

    ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cells_);
    for (int x = 0; ghostty_render_state_row_cells_next(cells_) && x < columns; ++x) {
      uint8_t utf8[128];
      GhosttyBuffer buffer{};
      buffer.ptr = utf8;
      buffer.cap = sizeof utf8;
      if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &buffer) == GHOSTTY_OUT_OF_SPACE) {
        buffer.len = 3;
        std::copy_n("\xef\xbf\xbd", 3, utf8);
      }
      bool styled = false;
      ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &styled);
      GhosttyStyle style{};
      if (styled) ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);

      GhosttyColorRgb value{};
      QColor fore = ink, back;
      if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &value) == GHOSTTY_SUCCESS) fore = colour(value);
      if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &value) == GHOSTTY_SUCCESS) back = colour(value);
      if (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) {
        const QColor swap = back.isValid() ? back : ground;
        back = fore;
        fore = swap;
      }
      if (style.flags & GHOSTTY_STYLE_FLAG_FAINT) fore = blend(fore, back.isValid() ? back : ground, 0.4);
      if (hasSelection && x >= selection.start_x && x <= selection.end_x) back = marked;
      const bool underCursor = solid && y == cursorRow && x == cursor.viewport_x;
      if (underCursor) fore = ground;
      if (back != backColour) {
        flushBack(x);
        backColour = back;
        backStart = x;
      }

      const bool empty = buffer.len == 0 || (style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE);
      const bool plain = empty || (buffer.len == 1 && utf8[0] < 0x80);
      const QString text = empty ? QStringLiteral(" ") : QString::fromUtf8(reinterpret_cast<const char*>(utf8), qsizetype(std::min(buffer.len, sizeof utf8)));
      if (!plain) flush();
      if (run.isEmpty()) runStart = x;
      const int underline = GHOSTTY_STYLE_UNDERLINE(style);
      const bool decorated = !empty || underline || (style.flags & (GHOSTTY_STYLE_FLAG_STRIKETHROUGH | GHOSTTY_STYLE_FLAG_OVERLINE));
      if (decorated) {
        QTextCharFormat format;
        format.setForeground(fore);
        if ((style.flags & GHOSTTY_STYLE_FLAG_BOLD) || x >= boldFrom) format.setFontWeight(QFont::Bold);
        if (style.flags & GHOSTTY_STYLE_FLAG_ITALIC) format.setFontItalic(true);
        if (underline) format.setFontUnderline(true);
        if (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) format.setFontStrikeOut(true);
        if (style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) format.setFontOverline(true);
        const int start = int(run.size()), length = int(text.size());
        if (!formats.isEmpty() && formats.back().start + formats.back().length == start && formats.back().format == format) {
          formats.back().length += length;
        } else {
          formats.append({start, length, format});
        }
      }
      run += text;
      if (!plain) flush();
    }
    flush();
    flushBack(columns);
  }
  const GhosttyRenderStateDirty done = GHOSTTY_RENDER_STATE_DIRTY_FALSE;
  ghostty_render_state_set(state_, GHOSTTY_RENDER_STATE_OPT_DIRTY, &done);

  drawImages(scene);

  clear(scene->cursor);
  if (cursorShown) {
    const QRectF cell(kPadding + kBar + cursor.viewport_x * cellWidth_, kPadding + cursor.viewport_y * cellHeight_, cellWidth_, cellHeight_);
    const QColor paint = theme.cursor_has_value ? colour(theme.cursor) : ink;
    const auto add = [&](QSGNode* parent, const QRectF& rect) {
      auto* box = window()->createRectangleNode();
      box->setRect(rect);
      box->setColor(paint);
      parent->appendChildNode(box);
    };
    const qreal line = std::max(2.0, std::round(cellWidth_ / 8));
    if (solid) {
      add(scene->rows[size_t(cursorRow)].back, cell);
    } else if (hasActiveFocus() && !commandMode_ && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR) {
      add(scene->cursor, {cell.x(), cell.y(), line, cell.height()});
    } else if (hasActiveFocus() && !commandMode_ && cursor.visual_style == GHOSTTY_CURSOR_STYLE_UNDERLINE) {
      add(scene->cursor, {cell.x(), cell.bottom() - line, cell.width(), line});
    } else {
      add(scene->cursor, {cell.x(), cell.y(), cell.width(), line});
      add(scene->cursor, {cell.x(), cell.bottom() - line, cell.width(), line});
      add(scene->cursor, {cell.x(), cell.y(), line, cell.height()});
      add(scene->cursor, {cell.right() - line, cell.y(), line, cell.height()});
    }
  }
  scene->cursorRow = cursorRow;
  return scene;
}
