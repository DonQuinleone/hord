#include "app/cursorpreview.h"

#include <cmath>

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QSGTransformNode>
#include <QStyleHints>

namespace {

struct Stop {
  int column, line;
  double seconds;
};
// Some typing, then jumps far enough to leave a trail.
constexpr Stop kStops[] = {{9, 3, 1.6}, {10, 3, 0.15}, {11, 3, 1.35}, {19, 0, 1.4}, {17, 2, 1.4}, {16, 1, 1.4}};

QColor rgb(GhosttyColorRgb c) { return QColor(c.r, c.g, c.b); }

}  // namespace

CursorPreview::CursorPreview(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  frames_.setInterval(16);
  connect(&frames_, &QTimer::timeout, this, &CursorPreview::tick);
  frames_.start();
}

void CursorPreview::setSettings(Settings* settings) {
  if (settings_ == settings) return;
  if (settings_) disconnect(settings_, nullptr, this, nullptr);
  settings_ = settings;
  if (settings_) connect(settings_, &Settings::changed, this, &CursorPreview::measure);
  measure();
  emit settingsChanged();
}

qreal CursorPreview::padding() const { return 8; }

QStringList CursorPreview::lines() const { return {"~/hord $ git status", "On branch master", "nothing to commit", "~/hord $ "}; }

int CursorPreview::typed() const { return std::clamp(stop_, 0, 2); }

void CursorPreview::tick() {
  if (!isVisible()) return;
  now_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
  double total = 0;
  for (const auto& stop : kStops) total += stop.seconds;
  double into = std::fmod(now_, total);
  int stop = 0;
  while (into >= kStops[stop].seconds) into -= kStops[stop++].seconds;
  if (stop != stop_) {
    stop_ = stop;
    litAt_ = now_;
    emit moved();
  }
  update();
}

QColor CursorPreview::ink() const { return settings_ ? rgb(settings_->terminalColours().foreground) : QColor(); }

void CursorPreview::measure() {
  if (!settings_) return;
  QFont font(settings_->font());
  font.setPixelSize(std::max(1, qRound(settings_->fontSize())));
  const QFontMetricsF metrics(font);
  cell_ = {metrics.horizontalAdvance('M'), std::ceil(metrics.ascent() + metrics.descent())};
  setImplicitSize(2 * padding() + 24 * cell_.width(), 2 * padding() + 4 * cell_.height());
  trail_.reset();
  emit measured();
  update();
}

QSGNode* CursorPreview::updatePaintNode(QSGNode* node, UpdatePaintNodeData*) {
  if (!settings_ || !window()) {
    delete node;
    return nullptr;
  }
  if (!node) {
    node = new QSGTransformNode;
    node->appendChildNode(window()->createRectangleNode());
    node->appendChildNode(new QSGTransformNode);
    node->appendChildNode(new QSGTransformNode);
  }
  const auto colours = settings_->terminalColours();
  auto* ground = static_cast<QSGRectangleNode*>(node->firstChild());
  ground->setRect(boundingRect());
  ground->setColor(rgb(colours.background));

  if (stop_ < 0) return node;
  const double now = now_;
  const int stop = stop_;

  const int time = QGuiApplication::styleHints()->cursorFlashTime();
  const auto light = settings_->cursorBlink() == "off" ? CursorLight{} : cursorLight(settings_->cursorAnimation(), now - litAt_, (time > 0 ? time : 1000) / 1000.0);
  const QPointF at(padding() + kStops[stop].column * cell_.width(), padding() + kStops[stop].line * cell_.height());
  const qreal line = std::max(1.5, cell_.width() / 8);
  const auto style = settings_->cursorStyle();
  const QRectF cell(at, cell_);
  const QRectF shape = style == GHOSTTY_CURSOR_STYLE_BAR         ? QRectF(at, QSizeF(line, cell_.height()))
                       : style == GHOSTTY_CURSOR_STYLE_UNDERLINE ? QRectF(at + QPointF(0, cell_.height() - line), QSizeF(cell_.width(), line))
                                                                 : cell;
  const auto cursorColour = rgb(colours.cursor);

  Triangles behind;
  if (settings_->cursorTrail() != "off") {
    trail_.follow(shape, cell_, settings_->cursorTrail(), settings_->cursorTrailLength() == "long", now);
    behind = trail_.triangles();
  } else trail_.reset();
  if (light.glow > 0) addHalo(behind, shape, cell_.height() * 0.45, float(0.45 * light.glow));
  drawTriangles(node->childAtIndex(1), behind, cursorColour);

  // Plain rectangles, which every renderer draws.
  std::vector<QRectF> parts = {shape};
  if (style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW)
    parts = {QRectF(at, QSizeF(cell_.width(), line)), QRectF(at + QPointF(0, cell_.height() - line), QSizeF(cell_.width(), line)),
             QRectF(at, QSizeF(line, cell_.height())), QRectF(at + QPointF(cell_.width() - line, 0), QSizeF(line, cell_.height()))};
  auto* cursor = node->childAtIndex(2);
  while (cursor->childCount() > int(parts.size())) delete cursor->lastChild();
  while (cursor->childCount() < int(parts.size())) cursor->appendChildNode(window()->createRectangleNode());
  auto colour = cursorColour;
  colour.setAlphaF(float(light.level));
  for (int i = 0; i < int(parts.size()); ++i) {
    auto* part = static_cast<QSGRectangleNode*>(cursor->childAtIndex(i));
    part->setRect(parts[size_t(i)]);
    part->setColor(colour);
  }
  return node;
}
