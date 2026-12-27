#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <QFont>
#include <QImage>
#include <QSGTexture>
#include <QSGTransformNode>

class QPainter;
class QQuickWindow;

// Red, green, blue and alpha, multiplied by alpha.
using Colour = std::array<uint8_t, 4>;

// A rectangle in device pixels: a piece of the glyph sheet, or a plain colour
// when it points at the sheet's first pixel.
struct Quad {
  int16_t x, y, width, height;
  Colour colour;
  uint16_t u = 0, v = 0;
};
using Quads = std::vector<Quad>;

// Every character drawn so far, side by side in one picture. Drawing text is
// then a matter of placing pieces of it, which costs the same for any script.
class GlyphSheet {
 public:
  enum Style { Bold = 1, Italic = 2 };

  // Returns true if the font is new, so that everything must be placed again.
  bool use(const QFont& font, qreal ratio, QSize cell);
  void add(Quads& quads, int x, int y, std::string_view text, int style, Colour colour);
  void addUnderline(Quads& quads, int x, int y, int kind, Colour colour);
  void addStrikethrough(Quads& quads, int x, int y, Colour colour) const;
  void addOverline(Quads& quads, int x, int y, Colour colour) const;

  // Set when a character found no room. The sheet has to be cleared and
  // everything placed again.
  bool full() const { return full_; }
  void clear();

  const QImage& image() const { return image_; }
  // The part of the picture in use, as a texture.
  std::shared_ptr<QSGTexture> texture(QQuickWindow* window);

 private:
  struct Glyph {
    bool drawn = false;
    bool coloured = false;
    int16_t x = 0, y = 0;
    uint16_t u = 0, v = 0, width = 0, height = 0;
  };
  struct Hash : std::hash<std::string_view> {
    using is_transparent = void;
  };

  Glyph draw(const std::function<void(QPainter&)>& paint);
  void place(Quads& quads, int x, int y, const Glyph& glyph, Colour colour) const;

  QFont font_;
  qreal ratio_ = 0;
  QSize cell_;
  int ascent_ = 0, underline_ = 0, strikethrough_ = 0, thickness_ = 1;

  QImage image_, canvas_;
  int x_ = 0, y_ = 0, rowHeight_ = 0;
  bool full_ = false, changed_ = false;
  std::shared_ptr<QSGTexture> texture_;
  std::array<Glyph, 4 * 128> ascii_;
  std::unordered_map<std::string, Glyph, Hash, std::equal_to<>> others_;
  Glyph curl_;
};

// Shows quads, in device pixels.
class QuadLayer : public QSGTransformNode {
 public:
  void show(QQuickWindow* window, GlyphSheet& sheet, const std::vector<const Quads*>& parts, QSize size);
};
