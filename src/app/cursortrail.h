#pragma once

#include <optional>
#include <random>
#include <vector>

#include <QColor>
#include <QRectF>
#include <QString>

class QSGNode;

struct TrailPoint {
  QPointF at;
  float alpha;
};
// Three points to a triangle.
using Triangles = std::vector<TrailPoint>;

void addRect(Triangles& out, const QRectF& rect, float alpha);
// Fades from the edge of a rectangle to nothing, this far out.
void addHalo(Triangles& out, const QRectF& rect, qreal reach, float alpha);
void drawTriangles(QSGNode* parent, const Triangles& triangles, QColor colour);

// How bright the cursor is a while after it was last lit, and how strongly it
// glows. "blink", "fade", "pulse" or "glow"; a period is one blink.
struct CursorLight {
  double level = 1, glow = 0;
};
CursorLight cursorLight(const QString& animation, double seconds, double period);

// What follows the cursor when it jumps: "smear", "comet", "sparks", "echo" or
// "ripple". Typing leaves none.
class CursorTrail {
 public:
  // Where the cursor is now, in any one unit, and the time in seconds.
  void follow(const QRectF& shape, const QSizeF& cell, const QString& style, bool longer, double now);
  // Starts again from where the cursor is, with nothing left behind.
  void settle(const QRectF& shape);
  void reset();
  // Whether there is more to draw after this.
  bool moving() const { return moving_; }
  const Triangles& triangles() const { return triangles_; }

 private:
  struct Spark {
    QPointF at, speed;
    double born, life;
    qreal size;
  };
  struct Jump {
    QRectF from, to;
    double at;
  };

  void smear(const QRectF& shape, const QSizeF& cell, bool comet, double life);

  std::optional<QRectF> last_;
  std::optional<QPointF> tail_;
  double now_ = 0, then_ = 0;
  bool trailing_ = false, moving_ = false;
  std::vector<Spark> sparks_;
  std::vector<Jump> jumps_;
  std::minstd_rand random_{7};
  Triangles triangles_;
};
