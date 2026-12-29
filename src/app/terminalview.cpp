#include "app/terminalview.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include <QAccessible>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QMimeData>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGVertexColorMaterial>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>
#include <QWheelEvent>

#include "app/glyphs.h"
#include "app/switcher.h"

namespace {

constexpr qreal kPadding = 8;
// How strong the light on copied commands is, and how much longer than other
// movements it lasts.
constexpr double kGlow = 0.45;
constexpr int kGlowFor = 3;
constexpr qreal kBar = 8;
constexpr int kLinesPerNotch = 3;
constexpr int kBlinkTime = 1000;
// How long a program can hold back what it draws, in milliseconds.
constexpr int kLongestHold = 1000;
constexpr int kMaxLinks = 500;
#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifiers kLinkKeys = Qt::ControlModifier;
#else
constexpr Qt::KeyboardModifiers kLinkKeys = Qt::ControlModifier | Qt::ShiftModifier;
#endif
// Marks where an image goes. Its colours and accents say which part of which.
constexpr std::string_view kImagePlaceholder = "\xf4\x8e\xbb\xae";

Colour colour(GhosttyColorRgb c) { return {c.r, c.g, c.b, 255}; }

Colour colour(const QColor& c) { return {uint8_t(c.red()), uint8_t(c.green()), uint8_t(c.blue()), 255}; }

Colour blend(Colour a, Colour b, qreal amount) {
  for (int i = 0; i < 4; ++i) a[i] = uint8_t(std::lround(a[i] + (b[i] - a[i]) * amount));
  return a;
}

int lineCountOf(const hord::Terminal& terminal, size_t command) {
  const auto output = terminal.output(command);
  return output.empty() ? 0 : int(std::count(output.begin(), output.end(), '\n')) + 1;
}

struct TrailPoint {
  QPointF at;
  uint8_t alpha;
};

// The points around the outside, in order.
std::vector<TrailPoint> hull(std::vector<TrailPoint> points) {
  std::sort(points.begin(), points.end(), [](const TrailPoint& a, const TrailPoint& b) {
    return a.at.x() < b.at.x() || (a.at.x() == b.at.x() && a.at.y() < b.at.y());
  });
  std::vector<TrailPoint> result;
  const auto side = [&](size_t from) {
    for (const auto& point : points) {
      while (result.size() >= from + 2) {
        const QPointF a = result[result.size() - 2].at, b = result.back().at - a, c = point.at - a;
        if (b.x() * c.y() - b.y() * c.x() > 0) break;
        result.pop_back();
      }
      result.push_back(point);
    }
    result.pop_back();
  };
  side(0);
  std::reverse(points.begin(), points.end());
  side(result.size());
  return result;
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

QString quoted(const QString& path) {
  static const QRegularExpression plain("^[A-Za-z0-9_@%+=:,./-]+$");
  return plain.match(path).hasMatch() ? path : "'" + QString(path).replace("'", "'\\''") + "'";
}

// Programs such as Claude Code take an image by its path. Those pasted a day
// ago have been read by now.
QString keep(const QImage& image) {
  const QDir directory(qEnvironmentVariableIsSet("HORD_HOME") ? Settings::directory() + "/pastes"
                                                              : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/hord/pastes");
  if (image.isNull() || !directory.mkpath(".") || !QFile::setPermissions(directory.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return {};
  const auto now = QDateTime::currentDateTime();
  for (const auto& old : directory.entryInfoList({"hord-paste-*.png"}, QDir::Files))
    if (old.lastModified().secsTo(now) > 24 * 60 * 60) QFile::remove(old.filePath());
  QFile file(directory.filePath(now.toString("'hord-paste-'yyyyMMdd-HHmmss-zzz'.png'")));
  if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFile::ReadOwner | QFile::WriteOwner)) return {};
  if (image.save(&file, "PNG")) return file.fileName();
  file.remove();
  return {};
}

}  // namespace

// Transform nodes throughout: the software renderer forgets the position of
// anything added later to a plain QSGNode.
struct TerminalView::Scene : QSGTransformNode {
  struct Row {
    Quads back, text;
  };
  struct Texture {
    uint64_t generation = 0;
    std::shared_ptr<QSGTexture> texture;
  };
  struct Placed {
    GhosttyImageLayer layer;
    int32_t z;
    QRectF target, source;
    std::shared_ptr<QSGTexture> texture;
  };

  Scene() {
    for (QSGNode* layer : std::initializer_list<QSGNode*>{behind, backs, trail, below, texts, above, cursor}) appendChildNode(layer);
  }
  QSGNode* behind = new QSGTransformNode;
  QuadLayer* backs = new QuadLayer;
  QSGNode* trail = new QSGTransformNode;
  QSGNode* below = new QSGTransformNode;
  QuadLayer* texts = new QuadLayer;
  QSGNode* above = new QSGTransformNode;
  QuadLayer* cursor = new QuadLayer;
  GlyphSheet sheet;
  std::vector<Row> rows;
  QHash<uint32_t, Texture> textures, used;
  std::vector<Placed> placed;
  int cursorRow = -1;
};

TerminalView::TerminalView(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  setFlag(ItemAcceptsInputMethod);
  setFlag(ItemAcceptsDrops);
  setAcceptedMouseButtons(Qt::AllButtons);
  setActiveFocusOnTab(true);
  setCursor(Qt::IBeamCursor);
  setAcceptHoverEvents(true);
  ghostty_mouse_encoder_new(nullptr, &mouseEncoder_);
  ghostty_mouse_event_new(nullptr, &mouseEvent_);
  // One report for each cell the pointer moves to.
  const bool once = true;
  ghostty_mouse_encoder_set(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &once);
  ghostty_render_state_row_iterator_new(nullptr, &rows_);
  ghostty_render_state_row_cells_new(nullptr, &cells_);
  ghostty_render_state_image_iterator_new(nullptr, &images_);
  hold_.setSingleShot(true);
  hold_.setInterval(kLongestHold);
  connect(&hold_, &QTimer::timeout, this, &QQuickItem::update);
  fit_.setSingleShot(true);
  connect(&fit_, &QTimer::timeout, this, [this] {
    if (session_) session_->resize({static_cast<uint16_t>(columns_), static_cast<uint16_t>(lines_), static_cast<uint32_t>(cell_.width()), static_cast<uint32_t>(cell_.height())});
  });
  glow_.setStartValue(kGlow);
  glow_.setEndValue(0.0);
  connect(&glow_, &QVariantAnimation::valueChanged, this, &TerminalView::redraw);
  animation_.setSingleShot(true);
  connect(&animation_, &QTimer::timeout, this, &QQuickItem::update);
  connect(&blink_, &QTimer::timeout, this, [this] {
    blinkedOff_ = !blinkedOff_;
    update();
  });
}

TerminalView::~TerminalView() {
  ghostty_render_state_image_iterator_free(images_);
  ghostty_render_state_row_cells_free(cells_);
  ghostty_render_state_row_iterator_free(rows_);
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
  hold_.stop();
  kept_ = false;
  copies_.clear();
  tail_.reset();
  glow_.stop();
  aim({});
  if (session) {
    connect(session, &Session::updated, this, &TerminalView::refresh);
    connect(session, &Session::held, this, &TerminalView::hold);
    connect(session, &Session::replaced, this, [this] {
      hold_.stop();
      copies_.clear();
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
  ratio_ = window()->effectiveDevicePixelRatio();
  font_ = QFont(settings_->font());
  font_.setPixelSize(std::max(1, qRound(settings_->fontSize())));
  font_.setKerning(false);
  font_.setFeature("liga", 0);
  font_.setFeature("calt", 0);
  font_.setHintingPreference(QFont::PreferNoHinting);
  font_.setStyleStrategy(QFont::NoSubpixelAntialias);
  const QFontMetricsF metrics(font_);
  cell_ = {std::max(1, pixels(metrics.horizontalAdvance('M'))), std::max(1, int(std::ceil((metrics.ascent() + metrics.descent()) * ratio_)))};
  tail_.reset();
  cellWidth_ = cell_.width() / ratio_;
  cellHeight_ = cell_.height() / ratio_;

  columns_ = std::clamp(int((width() - 2 * kPadding - kBar) / cellWidth_), 2, 2000);
  lines_ = std::clamp(int((height() - 2 * kPadding) / cellHeight_), 1, 1000);
  if (session_ && width() > 0 && height() > 0) fit_.start(0);
  redraw();
}

void TerminalView::redraw() {
  redraw_ = true;
  update();
}

void TerminalView::showCursor() {
  if (std::exchange(blinkedOff_, false)) update();
  if (blink_.isActive()) blink_.start();
}

void TerminalView::refresh() {
  showCursor();
  if (first_ >= 0) {
    redraw_ = true;
    emit selectionChanged();
  }
  emit scrolled();
  update();
}

void TerminalView::hold(bool held) {
  if (!held) return hold_.stop();
  // Some programs start the next picture as soon as one is done, so keep the
  // first that was done since the window was last drawn.
  if (!std::exchange(kept_, true)) capture();
  hold_.start();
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

bool TerminalView::newestFirst() const {
  GhosttyTerminalScreen screen{};
  if (!handle() || !settings_ || !settings_->newestFirst()) return false;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
  return screen == GHOSTTY_TERMINAL_SCREEN_PRIMARY;
}

qint64 TerminalView::Layout::length() const {
  return std::accumulate(groups.begin(), groups.end(), qint64(0), [](qint64 sum, const hord::Rows& rows) { return sum + rows.to - rows.from; });
}

qint64 TerminalView::Layout::lineOf(qint64 row) const {
  qint64 line = 0;
  for (const auto& rows : groups) {
    if (row >= rows.from && row < rows.to) return line + row - rows.from;
    line += rows.to - rows.from;
  }
  return 0;
}

qint64 TerminalView::Layout::rest() const {
  // The end of a command that is still running matters more than its start.
  return groups.empty() ? 0 : std::max<qint64>(0, qint64(groups.front().to) - groups.front().from - lines);
}

int TerminalView::Pass::lineOf(int y) const {
  for (const auto& strip : strips) {
    if (y >= strip.y && y < strip.y + strip.count) return strip.line + y - strip.y;
  }
  return -1;
}

TerminalView::Layout TerminalView::layout(bool all) const {
  Layout result;
  if (!handle()) return result;
  GhosttyTerminalScrollbar bar{};
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);
  result.lines = qint64(bar.len);
  if (!newestFirst()) {
    result.groups = {{0, uint32_t(bar.total)}};
    result.top = qint64(bar.offset);
    return result;
  }
  const auto& terminal = *session_->terminal();
  const auto held = terminal.position(terminal.held);
  result.groups = terminal.newestFirst(all || held ? UINT32_MAX : uint32_t(bar.len));
  result.top = held ? std::clamp<qint64>(result.lineOf(held->y), 0, std::max<qint64>(0, result.length() - result.lines)) : result.rest();
  return result;
}

std::vector<TerminalView::Pass> TerminalView::passes() const {
  const auto shown = layout(false);
  const int lines = int(shown.lines);
  if (!newestFirst()) return {{shown.top, {{0, lines, 0}}}};
  std::vector<Strip> left;
  qint64 line = -shown.top;
  for (const auto& rows : shown.groups) {
    const qint64 size = qint64(rows.to) - rows.from, hidden = std::max<qint64>(0, -line), at = line + hidden;
    if (at >= lines) break;
    if (size > hidden) left.push_back({int(rows.from + hidden), int(std::min(size - hidden, lines - at)), int(at)});
    line += size;
  }
  std::vector<Pass> result;
  while (!left.empty()) {
    int end = 0;
    for (const auto& strip : left) end = std::max(end, strip.y + strip.count);
    Pass pass{std::max(0, end - lines), {}};
    std::vector<Strip> next;
    for (const auto& strip : left) {
      const int before = std::clamp(int(pass.from) - strip.y, 0, strip.count);
      if (before > 0) next.push_back({strip.y, before, strip.line});
      if (before < strip.count) pass.strips.push_back({strip.y + before - int(pass.from), strip.count - before, strip.line + before});
    }
    result.push_back(std::move(pass));
    left = std::move(next);
  }
  return result;
}

void TerminalView::capture() {
  const bool inOrder = !newestFirst();
  auto passes = this->passes();
  // A copy takes in only what changed since the last one was made, so copies of
  // different rows cannot follow on from each other.
  if (!inOrder || !inOrder_) copies_.clear();
  inOrder_ = inOrder;
  copies_.resize(passes.size());
  for (size_t i = 0; i < passes.size(); ++i) {
    auto& [pass, state, links] = copies_[i];
    pass = std::move(passes[i]);
    if (!state) {
      GhosttyRenderState made = nullptr;
      ghostty_render_state_new(nullptr, &made);
      state.reset(made);
    }
    if (!inOrder) moveViewport(GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW, size_t(pass.from));
    ghostty_render_state_update(state.get(), handle());
    findLinks(copies_[i]);
  }
  if (!inOrder) moveViewport(GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM);
}

void TerminalView::findLinks(Copy& copy) {
  auto* state = copy.state.get();
  GhosttyRenderStateDirty dirty{};
  ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirty);
  if (dirty == GHOSTTY_RENDER_STATE_DIRTY_FALSE) return;
  uint16_t lines = 0;
  ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_ROWS, &lines);
  const auto before = std::exchange(copy.links, {});
  copy.links.resize(lines);
  size_t rows = 0;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_TOTAL_ROWS, &rows);
  const auto from = uint32_t(copy.pass.from), to = std::min(from + lines, uint32_t(rows));
  for (const auto& link : session_->terminal()->links(from, to)) {
    for (const auto& part : link.parts) {
      if (part.row >= from && part.row < to) copy.links[part.row - from].emplace_back(part.first, part.last);
    }
  }
  // A change in one row can make or end a link in another.
  ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rows_);
  for (size_t y = 0; ghostty_render_state_row_iterator_next(rows_) && y < lines; ++y) {
    if (y < before.size() && before[y] == copy.links[y]) continue;
    const bool changed = true;
    ghostty_render_state_row_set(rows_, GHOSTTY_RENDER_STATE_ROW_OPT_DIRTY, &changed);
  }
}

void TerminalView::aim(Qt::KeyboardModifiers modifiers) {
  std::optional<hord::Link> found;
  if (pointer_ && handle() && (modifiers & kLinkKeys) == kLinkKeys) {
    if (const auto at = contentAt(*pointer_)) found = session_->terminal()->linkAt(*at);
  }
  if (!found && !link_) return;
  link_ = std::move(found);
  setCursor(link_ ? Qt::PointingHandCursor : Qt::IBeamCursor);
  emit linkChanged();
}

bool TerminalView::scrolledBack() const {
  if (!handle()) return false;
  if (newestFirst()) return session_->terminal()->position(session_->terminal()->held).has_value();
  bool active = true;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_VIEWPORT_ACTIVE, &active);
  return !active;
}

void TerminalView::moveViewport(GhosttyTerminalScrollViewportTag tag, size_t row) const {
  GhosttyTerminalScrollViewport to{};
  to.tag = tag;
  if (tag == GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW) to.value.row = row;
  ghostty_terminal_scroll_viewport(handle(), to);
}

void TerminalView::scrollTo(qint64 line) {
  if (!handle()) return;
  const auto shown = layout(true);
  line = std::clamp<qint64>(line, 0, std::max<qint64>(0, shown.length() - shown.lines));
  if (!newestFirst()) {
    moveViewport(GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW, size_t(line));
  } else {
    auto& terminal = *session_->terminal();
    terminal.held.reset();
    if (line != shown.rest()) {
      qint64 left = line;
      for (const auto& rows : shown.groups) {
        const qint64 size = qint64(rows.to) - rows.from;
        if (left < size) {
          terminal.held = terminal.track(GHOSTTY_POINT_TAG_SCREEN, 0, uint32_t(rows.from + left));
          break;
        }
        left -= size;
      }
    }
  }
  redraw();
  emit scrolled();
}

void TerminalView::scrollToPrompt() {
  if (!handle() || !scrolledBack()) return;
  session_->terminal()->held.reset();
  moveViewport(GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM);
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
  // Show the end being moved, with its command line at the top if the whole
  // of it does not fit.
  const auto focus = size_t(extending_ && anchor_ == first_ ? last_ : first_);
  const auto command = terminal.commands(focus, 1).front();
  const auto shown = layout(true);
  const qint64 top = shown.lineOf(command.row), end = top + command.endRow - command.row;
  if (top < shown.top || end - top >= shown.lines) scrollTo(top);
  else if (end > shown.top + shown.lines) scrollTo(end - shown.lines);
  if (QAccessible::isActive()) {
    QAccessibleAnnouncementEvent spoken(this, QString::fromStdString(command.text) + ", " + lineCount(lineCountOf(terminal, focus)));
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
  for (const auto& command : session_->terminal()->commands()) {
    result.append(QVariantMap{{"text", QString::fromStdString(command.text)}, {"lines", int(command.endRow - command.lastRow) - 1}});
  }
  return result;
}

QVariantList TerminalView::links() const {
  QVariantList result;
  if (!handle()) return result;
  for (const auto& address : session_->terminal()->addresses(kMaxLinks)) result.append(QString::fromStdString(address));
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
  if (!parts.isEmpty() && settings_->motion()) {
    glowFirst_ = first;
    glowLast_ = last;
    glow_.setDuration(kGlowFor * settings_->motion());
    glow_.start();
  }
  if (commandMode_ && first_ >= 0) {
    leaveSelection();
    scrollToPrompt();
  }
}

// Files go in as their paths, as in other terminals. A file copied in a file
// manager also comes with its name as text.
QString TerminalView::pasted(const QMimeData* data) {
  if (!data) return {};
  QStringList paths;
  for (const auto& url : data->urls())
    if (url.isLocalFile()) paths.append(quoted(url.toLocalFile()));
  if (!paths.isEmpty()) return paths.join(' ');
  if (data->hasText()) return data->text();
  if (!data->hasImage()) return {};
  const auto path = keep(qvariant_cast<QImage>(data->imageData()));
  if (path.isEmpty()) emit message(tr("The image could not be kept"));
  return path.isEmpty() ? path : quoted(path);
}

void TerminalView::paste(const QString& text, bool sure) {
  if (!session_ || text.isEmpty()) return;
  if (!session_->paste(text.toUtf8(), sure)) {
    unsafe_ = text;
    return emit action("confirm-paste");
  }
  leaveSelection();
  scrollToPrompt();
}

void TerminalView::dragEnterEvent(QDragEnterEvent* event) { dragMoveEvent(event); }

void TerminalView::dragMoveEvent(QDragMoveEvent* event) {
  const auto* data = event->mimeData();
  if (data->hasUrls() || data->hasText() || data->hasImage()) event->acceptProposedAction();
  else event->ignore();
}

void TerminalView::dropEvent(QDropEvent* event) {
  event->acceptProposedAction();
  // So that the question about a paste that runs goes to this terminal.
  forceActiveFocus();
  paste(pasted(event->mimeData()));
}

bool TerminalView::run(const QString& id) {
  // These go up and down the window, whichever way round it is.
  const int up = newestFirst() ? 1 : -1;
  if (id == "previous-command") step(up, false);
  else if (id == "next-command") step(-up, false);
  else if (id == "extend-previous") step(up, true);
  else if (id == "extend-next") step(-up, true);
  else if (id == "extend") {
    if (first_ < 0) step(up, false);
    extending_ = !extending_;
    anchor_ = first_;
    if (!extending_) choose(first_, first_);
  } else if (id == "first-command" || id == "last-command") {
    const int target = (id == "first-command") == (up < 0) ? 0 : commandCount() - 1;
    if (extending_) choose(std::min(anchor_, target), std::max(anchor_, target));
    else showCommand(target);
  } else if (id == "copy") copy(false);
  else if (id == "copy-with-command") copy(true);
  else if (id == "paste") paste(pasted(QGuiApplication::clipboard()->mimeData()));
  else if (id == "paste-anyway") paste(std::exchange(unsafe_, {}), true);
  else if (id == "command-mode") {
    commandMode_ = true;
    if (first_ < 0 && commandCount() > 0) showCommand(commandCount() - 1);
    emit selectionChanged();
  } else if (id == "terminal-mode") {
    leaveSelection();
    clearTextSelection();
    scrollToPrompt();
  } else if (id == "page-up") scrollBy(-std::max(1, lines_ - 1));
  else if (id == "page-down") scrollBy(std::max(1, lines_ - 1));
  else if (id == "half-page-up") scrollBy(-std::max(1, lines_ / 2));
  else if (id == "half-page-down") scrollBy(std::max(1, lines_ / 2));
  else if (id == "top") scrollTo(0);
  else if (id == "bottom") scrollTo(std::numeric_limits<qint64>::max());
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

// The keys held once this one is down, which an event does not count itself.
static Qt::KeyboardModifier modifierOf(int key) {
  return key == Qt::Key_Control ? Qt::ControlModifier : key == Qt::Key_Shift ? Qt::ShiftModifier : Qt::NoModifier;
}

void TerminalView::keyPressEvent(QKeyEvent* event) {
  event->accept();
  aim(event->modifiers() | modifierOf(event->key()));
  if (!settings_) return;
  showCursor();
  // Without a mode, a jump is left by typing or with Escape.
  if (!commandMode_ && first_ >= 0 && event->key() == Qt::Key_Escape) return void(run("terminal-mode"));
  const auto match = settings_->keymap().press(*event, commandMode_ ? Keymap::CommandMode : Keymap::TerminalMode);
  if (!match.action.isEmpty()) {
    if (!run(match.action)) emit action(match.action);
    return;
  }
  if (!match.pending && !session_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) return emit action("new-shell");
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
  scrollToPrompt();
  emit message({});
  session_->send(bytes);
}

void TerminalView::keyReleaseEvent(QKeyEvent* event) {
  event->accept();
  aim(event->modifiers() & ~modifierOf(event->key()));
  if (commandMode_ || !handle() || event->isAutoRepeat()) return;
  const auto bytes = keys_.encode(handle(), *event, true, settings_->optionAsAlt());
  if (!bytes.isEmpty()) session_->report(bytes);
}

void TerminalView::inputMethodEvent(QInputMethodEvent* event) {
  if (!commandMode_ && session_ && !event->commitString().isEmpty()) {
    leaveSelection();
    scrollToPrompt();
    session_->send(event->commitString().toUtf8());
  }
  event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const {
  if (query == Qt::ImEnabled) return true;
  if (query == Qt::ImCursorRectangle && handle()) {
    uint16_t x = 0, y = 0;
    size_t above = 0;
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS, &above);
    const auto shown = layout(false);
    return QRectF(kPadding + kBar + x * cellWidth_, kPadding + (shown.lineOf(qint64(above) + y) - shown.top) * cellHeight_, cellWidth_, cellHeight_);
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
void TerminalView::focusOutEvent(QFocusEvent*) {
  aim({});
  focusChanged(GHOSTTY_FOCUS_LOST);
}

QPoint TerminalView::cellAt(QPointF position) const {
  return {std::clamp(int((position.x() - kPadding - kBar) / cellWidth_), 0, std::max(0, columns_ - 1)),
          std::clamp(int((position.y() - kPadding) / cellHeight_), 0, std::max(0, lines_ - 1))};
}

std::optional<GhosttyPointCoordinate> TerminalView::contentAt(QPointF position) const {
  const auto cell = cellAt(position);
  const auto shown = layout(true);
  qint64 line = shown.top + cell.y();
  for (const auto& rows : shown.groups) {
    const qint64 size = qint64(rows.to) - rows.from;
    if (line < size) return GhosttyPointCoordinate{uint16_t(cell.x()), uint32_t(rows.from + line)};
    line -= size;
  }
  return {};
}

bool TerminalView::reportMouse(GhosttyMouseAction action, Qt::MouseButton button, QPointF position, Qt::KeyboardModifiers modifiers) {
  bool tracking = false;
  if (!handle() || (modifiers & Qt::ShiftModifier)) return false;
  ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
  if (!tracking) return false;
  if (newestFirst()) {
    // Programs count from the top of their own screen.
    uint16_t lines = 0;
    size_t above = 0;
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_ROWS, &lines);
    ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS, &above);
    const auto at = contentAt(position);
    const bool own = at && at->y >= above;
    if (!own && action == GHOSTTY_MOUSE_ACTION_PRESS) return false;
    position.ry() += ((own ? int(at->y - above) : lines - 1) - cellAt(position).y()) * cellHeight_;
  }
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
  pointer_ = event->position();
  aim(event->modifiers());
  if (link_ && event->button() == Qt::LeftButton) return void(pressed_ = link_->address);
  if (reportMouse(GHOSTTY_MOUSE_ACTION_PRESS, event->button(), event->position(), event->modifiers())) return;
  if (event->button() != Qt::LeftButton) return;
  clearTextSelection();
  selecting_ = false;
  const auto at = contentAt(event->position());
  dragging_ = at.has_value();
  if (at) dragStart_ = *at;
  redraw();
}

void TerminalView::mouseMoveEvent(QMouseEvent* event) {
  pointer_ = event->position();
  if (!pressed_.empty()) return;
  if (!dragging_) {
    const auto buttons = event->buttons();
    const auto held = buttons & Qt::LeftButton ? Qt::LeftButton : buttons & Qt::RightButton ? Qt::RightButton : buttons & Qt::MiddleButton ? Qt::MiddleButton : Qt::NoButton;
    reportMouse(GHOSTTY_MOUSE_ACTION_MOTION, held, event->position(), event->modifiers());
    return;
  }
  if (!handle()) return;
  if (event->position().y() < 0) scrollBy(-1);
  if (event->position().y() > height()) scrollBy(1);
  const auto shown = layout(true);
  const auto group = std::find_if(shown.groups.begin(), shown.groups.end(), [&](const hord::Rows& rows) { return dragStart_.y >= rows.from && dragStart_.y < rows.to; });
  if (group == shown.groups.end()) return;
  // What is next to a command here is not what is next to it in the text.
  const auto cell = cellAt(event->position());
  const qint64 row = group->from + shown.top + cell.y() - shown.lineOf(group->from);
  const GhosttyPointCoordinate end = row < group->from ? GhosttyPointCoordinate{0, group->from}
                                     : row >= group->to ? GhosttyPointCoordinate{uint16_t(columns_ - 1), group->to - 1}
                                                        : GhosttyPointCoordinate{uint16_t(cell.x()), uint32_t(row)};
  // A click that trembles is still a click.
  if (!selecting_ && end.x == dragStart_.x && end.y == dragStart_.y) return;
  selecting_ = true;
  GhosttySelection selection{};
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = dragStart_;
  if (ghostty_terminal_grid_ref(handle(), point, &selection.start) != GHOSTTY_SUCCESS) return;
  point.value.coordinate = end;
  if (ghostty_terminal_grid_ref(handle(), point, &selection.end) != GHOSTTY_SUCCESS) return;
  ghostty_terminal_set(handle(), GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
  redraw();
}

void TerminalView::mouseReleaseEvent(QMouseEvent* event) {
  pointer_ = event->position();
  aim(event->modifiers());
  if (const auto pressed = std::exchange(pressed_, {}); !pressed.empty()) {
    if (link_ && link_->address == pressed) QDesktopServices::openUrl(QUrl(QString::fromStdString(pressed)));
    return;
  }
  if (!dragging_) reportMouse(GHOSTTY_MOUSE_ACTION_RELEASE, event->button(), event->position(), event->modifiers());
  dragging_ = false;
}

void TerminalView::hoverMoveEvent(QHoverEvent* event) {
  pointer_ = event->position();
  aim(event->modifiers());
  reportMouse(GHOSTTY_MOUSE_ACTION_MOTION, Qt::NoButton, event->position(), event->modifiers());
}

void TerminalView::hoverLeaveEvent(QHoverEvent*) {
  pointer_.reset();
  aim({});
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent* event) {
  if (link_) return;
  if (reportMouse(GHOSTTY_MOUSE_ACTION_PRESS, event->button(), event->position(), event->modifiers()) || !handle()) return;
  const auto at = contentAt(event->position());
  if (!at) return;
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = *at;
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
  aim(event->modifiers());
}

void TerminalView::findImages(Scene* scene, const Copy& copy) {
  GhosttyKittyGraphics graphics = nullptr;
  if (ghostty_terminal_get(handle(), GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS || !graphics) return;
  if (ghostty_render_state_get(copy.state.get(), GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &images_) != GHOSTTY_SUCCESS) return;

  while (ghostty_render_state_image_iterator_next(images_)) {
    const auto get = [this]<typename T>(GhosttyRenderStateImageData key, T value) {
      ghostty_render_state_image_get(images_, key, &value);
      return value;
    };
    if (get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL, GhosttyImageProtocol{}) != GHOSTTY_IMAGE_PROTOCOL_KITTY) continue;
    const auto id = get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID, uint32_t{});
    const auto generation = get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION, uint64_t{});
    auto texture = scene->used.value(id);
    if (!texture.texture) texture = scene->textures.value(id);
    if (!texture.texture || texture.generation != generation) {
      const auto image = readImage(graphics, id);
      if (image.isNull()) continue;
      texture = {generation, std::shared_ptr<QSGTexture>(window()->createTextureFromImage(image))};
    }
    scene->used.insert(id, texture);
    const QRectF target(
        pixels(kPadding + kBar) + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL, int32_t{}) * cell_.width() + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X, uint32_t{}),
        pixels(kPadding) + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW, int32_t{}) * cell_.height() + get(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y, uint32_t{}),
        get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH, uint32_t{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT, uint32_t{}));
    const QRectF source(get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X, uint32_t{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y, uint32_t{}),
                        get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH, uint32_t{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT, uint32_t{}));
    const QTransform into = QTransform::fromTranslate(-target.x(), -target.y()) * QTransform::fromScale(source.width() / target.width(), source.height() / target.height()) *
                            QTransform::fromTranslate(source.x(), source.y());
    for (const auto& strip : copy.pass.strips) {
      const QRectF part = target & QRectF(0, pixels(kPadding) + strip.y * cell_.height(), pixels(width()), strip.count * cell_.height());
      if (part.isEmpty()) continue;
      scene->placed.push_back({get(GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER, GhosttyImageLayer{}), get(GHOSTTY_RENDER_STATE_IMAGE_DATA_Z, int32_t{}),
                               part.translated(0, (strip.line - strip.y) * cell_.height()), into.mapRect(part), texture.texture});
    }
  }
}

void TerminalView::drawImages(Scene* scene) {
  clear(scene->behind);
  clear(scene->below);
  clear(scene->above);
  std::stable_sort(scene->placed.begin(), scene->placed.end(), [](const Scene::Placed& a, const Scene::Placed& b) { return a.z < b.z; });
  for (const auto& image : scene->placed) {
    auto* node = window()->createImageNode();
    node->setTexture(image.texture.get());
    node->setOwnsTexture(false);
    node->setFiltering(QSGTexture::Linear);
    node->setRect(image.target);
    node->setSourceRect(image.source);
    auto* layer = image.layer == GHOSTTY_IMAGE_LAYER_ABOVE_TEXT ? scene->above : image.layer == GHOSTTY_IMAGE_LAYER_BELOW_TEXT ? scene->below : scene->behind;
    layer->appendChildNode(node);
  }
  scene->placed.clear();
  scene->textures = std::exchange(scene->used, {});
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

  if (!hold_.isActive() || copies_.empty()) capture();
  kept_ = false;
  GhosttyRenderStateColors theme{};
  theme.size = sizeof theme;
  GhosttyRenderStateCursor cursor{};
  const auto draw = [&](bool all) {
    if (!inOrder_) scene->rows.clear();
    for (const auto& copy : copies_) {
      auto* state = copy.state.get();
      uint16_t lines = 0;
      ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_ROWS, &lines);
      ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_COLORS, &theme);
      GhosttyRenderStateDirty dirty{};
      ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirty);
      GhosttyRenderStateCursor here{};
      here.size = sizeof here;
      ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_CURSOR, &here);
      const int line = here.viewport_has_value ? copy.pass.lineOf(here.viewport_y) : -1;
      here.viewport_has_value = line >= 0;
      if (line >= 0) here.viewport_y = uint16_t(line);
      if (line >= 0 || !cursor.viewport_has_value) cursor = here;

      all = all || !inOrder_ || dirty == GHOSTTY_RENDER_STATE_DIRTY_FULL || scene->rows.size() != lines;
      scene->rows.resize(lines);
      drawRows(scene, copy, all, theme, here);
      findImages(scene, copy);
      const GhosttyRenderStateDirty done = GHOSTTY_RENDER_STATE_DIRTY_FALSE;
      ghostty_render_state_set(state, GHOSTTY_RENDER_STATE_OPT_DIRTY, &done);
    }
  };
  const bool newFont = scene->sheet.use(font_, ratio_, cell_);
  draw(std::exchange(redraw_, false) || newFont);
  if (scene->sheet.full()) {
    scene->sheet.clear();
    scene->placed.clear();
    draw(true);
  }

  // Characters are drawn pixel for pixel, so they have to start on one.
  const QPointF corner = mapToScene({}) * ratio_;
  QMatrix4x4 matrix;
  matrix.scale(1 / ratio_);
  matrix.translate(float(std::round(corner.x()) - corner.x()), float(std::round(corner.y()) - corner.y()));
  scene->setMatrix(matrix);

  const QSize size(pixels(width()), pixels(height()));
  std::vector<const Quads*> backs, texts;
  for (const auto& row : scene->rows) {
    backs.push_back(&row.back);
    texts.push_back(&row.text);
  }
  scene->backs->show(window(), scene->sheet, backs, size);
  scene->texts->show(window(), scene->sheet, texts, size);
  drawImages(scene);
  drawTrail(scene, theme, cursor);
  drawCursor(scene, theme, cursor);

  const auto when = settings_->cursorBlink();
  const bool blinks = cursor.visible && hasActiveFocus() && !commandMode_ && !session_->ended() && (when == "on" || (when != "off" && cursor.blinking));
  if (blinks != blink_.isActive()) {
    QMetaObject::invokeMethod(this, [this, blinks] {
      const int time = QGuiApplication::styleHints()->cursorFlashTime();
      if (blinks) blink_.start((time > 0 ? time : kBlinkTime) / 2);
      else blink_.stop();
      showCursor();
    }, Qt::QueuedConnection);
  }
  return scene;
}

bool TerminalView::cursorShown(const GhosttyRenderStateCursor& cursor) const {
  return cursor.visible && cursor.viewport_has_value && !session_->ended() && !blinkedOff_;
}

bool TerminalView::cursorSolid(const GhosttyRenderStateCursor& cursor) const {
  return cursorShown(cursor) && hasActiveFocus() && !commandMode_ && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK;
}

void TerminalView::drawRows(Scene* scene, const Copy& copy, bool all, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor) {
  uint16_t columns = 0;
  ghostty_render_state_get(copy.state.get(), GHOSTTY_RENDER_STATE_DATA_COLS, &columns);
  const Colour ground = colour(theme.background), ink = colour(theme.foreground);
  const Colour marked = blend(ground, ink, 0.35);
  const Colour band = colour(QColor(settings_->colours()["block"].toString()));
  const int cursorRow = cursorShown(cursor) ? cursor.viewport_y : -1;
  const bool solid = cursorSolid(cursor);

  std::vector<hord::Command> chosen, copied;
  if (first_ >= 0) chosen = session_->terminal()->commands(size_t(first_), size_t(last_ - first_) + 1);
  if (glow_.state() == QAbstractAnimation::Running) copied = session_->terminal()->commands(size_t(glowFirst_), size_t(glowLast_ - glowFirst_) + 1);
  const Colour light = blend({}, colour(accent_), glow_.currentValue().toDouble());

  const int left = pixels(kPadding + kBar);
  ghostty_render_state_get(copy.state.get(), GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rows_);
  for (int y = 0; ghostty_render_state_row_iterator_next(rows_); ++y) {
    const int line = copy.pass.lineOf(y);
    if (line < 0 || line >= int(scene->rows.size())) continue;
    bool rowDirty = false;
    ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_DIRTY, &rowDirty);
    if (!all && !rowDirty && line != cursorRow && line != scene->cursorRow) continue;
    const bool clean = false;
    ghostty_render_state_row_set(rows_, GHOSTTY_RENDER_STATE_ROW_OPT_DIRTY, &clean);

    auto& row = scene->rows[size_t(line)];
    const qint64 number = copy.pass.from + y;
    row.back.clear();
    row.text.clear();
    const int top = pixels(kPadding) + line * cell_.height();
    const auto fill = [&](int x, int width, Colour with) {
      row.back.push_back({int16_t(x), int16_t(top), int16_t(width), int16_t(cell_.height()), with});
    };
    if (!chosen.empty() && number >= chosen.front().row && number < chosen.back().endRow) {
      fill(0, pixels(width()), band);
      fill(0, pixels(kBar), colour(accent_));
    }
    if (!copied.empty() && number >= copied.front().row && number < copied.back().endRow) fill(0, pixels(width()), light);

    // The first column of a chosen command's own text on this row.
    int boldFrom = columns;
    for (const auto& command : chosen) {
      if (number == command.typed.y) boldFrom = command.typed.x;
      else if (number > command.typed.y && number <= command.lastRow) boldFrom = 0;
    }

    GhosttyRenderStateRowSelection selection{};
    selection.size = sizeof selection;
    const bool hasSelection = ghostty_render_state_row_get(rows_, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;

    // No colour of its own is all zeros.
    Colour backColour{};
    int backStart = 0;
    const auto endBack = [&](int until) {
      if (backColour[3]) fill(left + backStart * cell_.width(), (until - backStart) * cell_.width(), backColour);
      backStart = until;
    };

    const auto linked = [&, links = size_t(y) < copy.links.size() ? &copy.links[size_t(y)] : nullptr](int x) {
      return links && std::any_of(links->begin(), links->end(), [x](const auto& link) { return x >= link.first && x <= link.second; });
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
      GhosttyStyle style{};
      GhosttyColorRgb value{};
      Colour fore = ink, back{};
      bool styled = false;
      ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &styled);
      if (styled) {
        ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);
        if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &value) == GHOSTTY_SUCCESS) fore = colour(value);
      }
      if (ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &value) == GHOSTTY_SUCCESS) back = colour(value);
      if (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) {
        const Colour swap = back[3] ? back : ground;
        back = fore;
        fore = swap;
      }
      if (style.flags & GHOSTTY_STYLE_FLAG_FAINT) fore = blend(fore, back[3] ? back : ground, 0.4);
      if (hasSelection && x >= selection.start_x && x <= selection.end_x) back = marked;
      if (solid && line == cursorRow && x == cursor.viewport_x) fore = ground;
      if (back != backColour) {
        endBack(x);
        backColour = back;
      }

      const int at = left + x * cell_.width();
      const bool link = linked(x);
      const int own = GHOSTTY_STYLE_UNDERLINE(style);
      if (const int kind = own || !link ? own : GHOSTTY_SGR_UNDERLINE_SINGLE) {
        const auto& with = style.underline_color;
        scene->sheet.addUnderline(row.text, at, top, kind,
                                  with.tag == GHOSTTY_STYLE_COLOR_RGB       ? colour(with.value.rgb)
                                  : with.tag == GHOSTTY_STYLE_COLOR_PALETTE ? colour(theme.palette[with.value.palette])
                                                                           : fore);
      }
      if (style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) scene->sheet.addOverline(row.text, at, top, fore);
      const std::string_view character(reinterpret_cast<const char*>(utf8), std::min(buffer.len, sizeof utf8));
      if (!character.empty() && !character.starts_with(kImagePlaceholder) && !(style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE)) {
        const int look = ((style.flags & GHOSTTY_STYLE_FLAG_BOLD) || link || x >= boldFrom ? GlyphSheet::Bold : 0) |
                         (style.flags & GHOSTTY_STYLE_FLAG_ITALIC ? GlyphSheet::Italic : 0);
        scene->sheet.add(row.text, at, top, character, look, fore);
      }
      if (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) scene->sheet.addStrikethrough(row.text, at, top, fore);
    }
    endBack(columns);
    if (solid && line == cursorRow) {
      fill(left + cursor.viewport_x * cell_.width(), cell_.width(), theme.cursor_has_value ? colour(theme.cursor) : ink);
    }
  }
  scene->cursorRow = cursorRow;
}

void TerminalView::drawTrail(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor) {
  const auto length = settings_->cursorTrail();
  if ((length != "short" && length != "long") || window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
    tail_.reset();
    return clear(scene->trail);
  }
  // Where the cursor was last seen is where the trail starts, even if the
  // program hides it on the way.
  if (!cursorShown(cursor)) return clear(scene->trail);

  const int width = cell_.width(), height = cell_.height(), line = std::max(pixels(2), width / 8);
  const QPointF at(pixels(kPadding + kBar) + cursor.viewport_x * width, pixels(kPadding) + cursor.viewport_y * height);
  const QRectF shape = cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR         ? QRectF(at, QSizeF(line, height))
                       : cursor.visual_style == GHOSTTY_CURSOR_STYLE_UNDERLINE ? QRectF(at + QPointF(0, height - line), QSizeF(width, line))
                                                                               : QRectF(at, QSizeF(width, height));
  const auto settle = [&] {
    tail_ = shape.center();
    trailing_ = false;
    clear(scene->trail);
  };
  if (!tail_ || !hasActiveFocus() || commandMode_) return settle();
  const QPointF jump = shape.center() - *tail_;
  const bool typing = std::abs(jump.x()) < 2.5 * width && std::abs(jump.y()) < 0.5 * height;
  if (!trailing_ && typing) return settle();

  const auto now = std::chrono::steady_clock::now();
  const double passed = trailing_ ? std::min(std::chrono::duration<double>(now - tailMoved_).count(), 0.05) : 0;
  tailMoved_ = now;
  *tail_ += jump * (1 - std::exp(-passed / (length == "short" ? 0.05 : 0.12)));
  const QPointF left = shape.center() - *tail_;
  trailing_ = std::hypot(left.x(), left.y()) > width / 2.0;
  if (!trailing_) return settle();

  // From the cursor to a smaller copy of it where the tail is, fading out.
  std::vector<TrailPoint> points;
  const QRectF end(*tail_ - QPointF(shape.width(), shape.height()) / 4, shape.size() / 2);
  for (const auto& corner : {shape.topLeft(), shape.topRight(), shape.bottomRight(), shape.bottomLeft()}) points.push_back({corner, 170});
  for (const auto& corner : {end.topLeft(), end.topRight(), end.bottomRight(), end.bottomLeft()}) points.push_back({corner, 0});
  const auto outline = hull(std::move(points));

  auto* node = static_cast<QSGGeometryNode*>(scene->trail->firstChild());
  if (!node) {
    node = new QSGGeometryNode;
    auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    node->setGeometry(geometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    scene->trail->appendChildNode(node);
  }
  const auto value = theme.cursor_has_value ? theme.cursor : theme.foreground;
  node->geometry()->allocate(3 * (int(outline.size()) - 2));
  auto* vertex = node->geometry()->vertexDataAsColoredPoint2D();
  for (size_t i = 2; i < outline.size(); ++i) {
    for (const auto& point : {outline[0], outline[i - 1], outline[i]}) {
      const auto part = [&](int colour) { return uint8_t(colour * point.alpha / 255); };
      vertex++->set(float(point.at.x()), float(point.at.y()), part(value.r), part(value.g), part(value.b), point.alpha);
    }
  }
  node->markDirty(QSGNode::DirtyGeometry);
  QMetaObject::invokeMethod(this, &QQuickItem::update, Qt::QueuedConnection);
}

void TerminalView::drawCursor(Scene* scene, const GhosttyRenderStateColors& theme, const GhosttyRenderStateCursor& cursor) {
  Quads quads;
  if (cursorShown(cursor) && !cursorSolid(cursor)) {
    const int width = cell_.width(), height = cell_.height(), line = std::max(pixels(2), width / 8);
    const int x = pixels(kPadding + kBar) + cursor.viewport_x * width, y = pixels(kPadding) + cursor.viewport_y * height;
    const auto add = [&](int atX, int atY, int w, int h) {
      quads.push_back({int16_t(x + atX), int16_t(y + atY), int16_t(w), int16_t(h), colour(theme.cursor_has_value ? theme.cursor : theme.foreground)});
    };
    const bool active = hasActiveFocus() && !commandMode_;
    if (active && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR) {
      add(0, 0, line, height);
    } else if (active && cursor.visual_style == GHOSTTY_CURSOR_STYLE_UNDERLINE) {
      add(0, height - line, width, line);
    } else {
      add(0, 0, width, line);
      add(0, height - line, width, line);
      add(0, 0, line, height);
      add(width - line, 0, line, height);
    }
  }
  scene->cursor->show(window(), scene->sheet, {&quads}, {pixels(width()), pixels(height())});
}
