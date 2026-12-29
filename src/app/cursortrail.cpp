#include "app/cursortrail.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

namespace {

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

void addFan(Triangles& out, const std::vector<TrailPoint>& outline) {
  for (size_t i = 2; i < outline.size(); ++i) out.insert(out.end(), {outline[0], outline[i - 1], outline[i]});
}

// The space between two rectangles, one inside the other.
void addFrame(Triangles& out, const QRectF& outer, const QRectF& inner, float outside, float inside) {
  const QPointF o[] = {outer.topLeft(), outer.topRight(), outer.bottomRight(), outer.bottomLeft()};
  const QPointF i[] = {inner.topLeft(), inner.topRight(), inner.bottomRight(), inner.bottomLeft()};
  for (int k = 0; k < 4; ++k) {
    const int next = (k + 1) % 4;
    out.insert(out.end(), {{o[k], outside}, {o[next], outside}, {i[next], inside}, {o[k], outside}, {i[next], inside}, {i[k], inside}});
  }
}

QRectF grown(const QRectF& rect, qreal by) { return rect.adjusted(-by, -by, by, by); }

double smoothstep(double x) {
  x = std::clamp(x, 0.0, 1.0);
  return x * x * (3 - 2 * x);
}

}  // namespace

void addRect(Triangles& out, const QRectF& rect, float alpha) {
  addFan(out, {{rect.topLeft(), alpha}, {rect.topRight(), alpha}, {rect.bottomRight(), alpha}, {rect.bottomLeft(), alpha}});
}

void addHalo(Triangles& out, const QRectF& rect, qreal reach, float alpha) { addFrame(out, grown(rect, reach), rect, 0, alpha); }

void drawTriangles(QSGNode* parent, const Triangles& triangles, QColor colour) {
  auto* node = static_cast<QSGGeometryNode*>(parent->firstChild());
  if (triangles.empty()) {
    if (node) {
      parent->removeChildNode(node);
      delete node;
    }
    return;
  }
  if (!node) {
    node = new QSGGeometryNode;
    auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    node->setGeometry(geometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    parent->appendChildNode(node);
  }
  node->geometry()->allocate(int(triangles.size()));
  auto* vertex = node->geometry()->vertexDataAsColoredPoint2D();
  for (const auto& point : triangles) {
    const float alpha = std::clamp(point.alpha, 0.0f, 1.0f) * float(colour.alphaF());
    const auto part = [&](int value) { return uint8_t(std::lround(value * alpha)); };
    vertex++->set(float(point.at.x()), float(point.at.y()), part(colour.red()), part(colour.green()), part(colour.blue()), part(255));
  }
  node->markDirty(QSGNode::DirtyGeometry);
}

CursorLight cursorLight(const QString& animation, double seconds, double period) {
  const double phase = std::fmod(seconds, period) / period, turn = 2 * std::numbers::pi * seconds / period;
  // The timer lands on the half period itself, so a little goes on top.
  if (animation == "blink") return {std::fmod(seconds + 0.01, period) < period / 2 ? 1.0 : 0.0};
  if (animation == "fade") return {phase < 0.5 ? 1 - smoothstep((phase - 0.35) / 0.15) : smoothstep((phase - 0.85) / 0.15)};
  if (animation == "pulse") return {0.65 + 0.35 * std::cos(turn / 1.5)};
  if (animation == "glow") return {1, 0.5 - 0.5 * std::cos(turn / 2)};
  return {};
}

void CursorTrail::reset() {
  last_.reset();
  tail_.reset();
  trailing_ = moving_ = false;
  sparks_.clear();
  jumps_.clear();
  triangles_.clear();
}

void CursorTrail::settle(const QRectF& shape) {
  reset();
  last_ = shape;
  tail_ = shape.center();
}

void CursorTrail::follow(const QRectF& shape, const QSizeF& cell, const QString& style, bool longer, double now) {
  now_ = now;
  triangles_.clear();
  if (!last_) return settle(shape);
  const QPointF from = last_->center(), to = shape.center(), jump = to - from;
  const bool jumped = std::abs(jump.x()) >= 2.5 * cell.width() || std::abs(jump.y()) >= 0.5 * cell.height();
  const double scale = longer ? 2 : 1;
  if (style != "smear" && style != "comet") tail_ = to;
  if (style != "sparks") sparks_.clear();
  if (style != "echo" && style != "ripple") jumps_.clear();

  if (jumped && style == "sparks") {
    std::uniform_real_distribution<double> unit(0, 1);
    const qreal distance = std::hypot(jump.x(), jump.y());
    const int count = int(std::clamp(1.5 * distance / cell.width(), 12.0, 48.0) * (longer ? 1.5 : 1));
    for (int i = 0; i < count; ++i) {
      const double along = unit(random_), angle = 2 * std::numbers::pi * unit(random_);
      const QPointF jitter = QPointF(unit(random_) - 0.5, unit(random_) - 0.5) * cell.height() * 0.6;
      const QPointF speed = QPointF(std::cos(angle), std::sin(angle)) * cell.height() * (0.5 + 2 * unit(random_)) - jump / distance * cell.height();
      // Those the cursor passed first are the first to go.
      sparks_.push_back({from + jump * along + jitter, speed, now, (0.25 + 0.25 * unit(random_)) * scale * (0.4 + 0.6 * along),
                         cell.height() * (0.12 + 0.12 * unit(random_))});
    }
  }
  if (jumped && (style == "echo" || style == "ripple")) jumps_.push_back({*last_, shape, now});
  last_ = shape;

  if (style == "smear" || style == "comet") smear(shape, cell, style == "comet", longer ? 0.12 : 0.05);
  std::erase_if(sparks_, [&](const Spark& spark) { return now - spark.born > spark.life; });
  for (const auto& spark : sparks_) {
    const double age = now - spark.born, left = 1 - age / spark.life;
    const QPointF at = spark.at + spark.speed * age * (1 - 0.5 * age / spark.life);
    const qreal size = spark.size * (0.5 + 0.5 * left);
    const TrailPoint top{at - QPointF(0, size), float(0.9 * left)}, right{at + QPointF(size, 0), top.alpha}, bottom{at + QPointF(0, size), top.alpha},
        left_{at - QPointF(size, 0), top.alpha};
    triangles_.insert(triangles_.end(), {top, right, bottom, top, bottom, left_});
  }
  const double life = (style == "echo" ? 0.3 : 0.4) * scale;
  std::erase_if(jumps_, [&](const Jump& jump) { return now - jump.at > life; });
  for (const auto& jump : jumps_) {
    const double age = now - jump.at;
    if (style == "echo") {
      const int count = longer ? 6 : 4;
      for (int i = 0; i < count; ++i) {
        const double along = double(i + 1) / (count + 1), fade = 1 - age / (life * (0.3 + 0.7 * along));
        if (fade <= 0) continue;
        QRectF ghost(QPointF(), jump.to.size() * (0.5 + 0.5 * along));
        ghost.moveCenter(jump.from.center() + (jump.to.center() - jump.from.center()) * along);
        addRect(triangles_, ghost, float(0.5 * along * fade));
      }
    } else {
      const double done = age / life;
      const qreal reach = cell.height() * (0.15 + 1.1 * done), width = cell.height() * 0.14;
      const auto alpha = float(0.7 * (1 - done) * (1 - done));
      const QRectF middle = grown(jump.to, reach);
      addFrame(triangles_, middle, grown(jump.to, std::max(0.0, reach - width)), alpha, 0);
      addFrame(triangles_, grown(jump.to, reach + width), middle, 0, alpha);
    }
  }
  moving_ = trailing_ || !sparks_.empty() || !jumps_.empty();
}

void CursorTrail::smear(const QRectF& shape, const QSizeF& cell, bool comet, double life) {
  const qreal width = cell.width();
  const QPointF centre = shape.center();
  if (!tail_) tail_ = centre;
  const QPointF jump = centre - *tail_;
  const bool typing = std::abs(jump.x()) < 2.5 * width && std::abs(jump.y()) < 0.5 * cell.height();
  if (!trailing_ && typing) {
    tail_ = centre;
    return;
  }
  const double passed = trailing_ ? std::min(now_ - then_, 0.05) : 0;
  then_ = now_;
  *tail_ += jump * (1 - std::exp(-passed / life));
  const QPointF left = centre - *tail_;
  const qreal distance = std::hypot(left.x(), left.y());
  trailing_ = distance > width / 2.0;
  if (!trailing_) {
    tail_ = centre;
    return;
  }

  if (comet) {
    const QPointF across = QPointF(-left.y(), left.x()) / distance * std::max(shape.width(), shape.height()) * 0.45;
    triangles_.insert(triangles_.end(), {{centre + across * 2, 0.2f}, {centre - across * 2, 0.2f}, {*tail_, 0}});
    triangles_.insert(triangles_.end(), {{centre + across, 0.75f}, {centre - across, 0.75f}, {*tail_, 0}});
    return addHalo(triangles_, shape, across.manhattanLength(), 0.3f);
  }
  // From the cursor to a smaller copy of it where the tail is, fading out.
  std::vector<TrailPoint> points;
  const QRectF end(*tail_ - QPointF(shape.width(), shape.height()) / 4, shape.size() / 2);
  for (const auto& corner : {shape.topLeft(), shape.topRight(), shape.bottomRight(), shape.bottomLeft()}) points.push_back({corner, 0.67f});
  for (const auto& corner : {end.topLeft(), end.topRight(), end.bottomRight(), end.bottomLeft()}) points.push_back({corner, 0});
  addFan(triangles_, hull(std::move(points)));
}
