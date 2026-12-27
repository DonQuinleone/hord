#include "app/glyphs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGMaterial>
#include <QSGRendererInterface>

#include <ghostty/vt.h>

namespace {

constexpr int kSheetWidth = 2048;
constexpr int kFirstHeight = 512;
constexpr int kMaxHeight = 4096;
constexpr int kGap = 1;

struct Vertex {
  float x, y, u, v;
  Colour colour;
};

const QSGGeometry::AttributeSet& attributes() {
  static const QSGGeometry::Attribute list[] = {
      QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType, QSGGeometry::PositionAttribute),
      QSGGeometry::Attribute::createWithAttributeType(1, 2, QSGGeometry::FloatType, QSGGeometry::TexCoordAttribute),
      QSGGeometry::Attribute::createWithAttributeType(2, 4, QSGGeometry::UnsignedByteType, QSGGeometry::ColorAttribute),
  };
  static const QSGGeometry::AttributeSet set = {3, sizeof(Vertex), list};
  return set;
}

class QuadMaterial : public QSGMaterial {
 public:
  QuadMaterial() { setFlag(Blending | NoBatching); }
  QSGMaterialType* type() const override {
    static QSGMaterialType type;
    return &type;
  }
  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
  int compare(const QSGMaterial* other) const override {
    const auto *mine = texture.get(), *theirs = static_cast<const QuadMaterial*>(other)->texture.get();
    return mine == theirs ? 0 : std::less<>()(mine, theirs) ? -1 : 1;
  }
  std::shared_ptr<QSGTexture> texture;
};

class QuadShader : public QSGMaterialShader {
 public:
  QuadShader() {
    setShaderFileName(VertexStage, ":/shaders/quads.vert.qsb");
    setShaderFileName(FragmentStage, ":/shaders/quads.frag.qsb");
  }
  bool updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*) override {
    char* data = state.uniformData()->data();
    const auto matrix = state.combinedMatrix();
    const auto size = static_cast<QuadMaterial*>(material)->texture->textureSize();
    const float rest[] = {float(size.width()), float(size.height()), state.opacity()};
    std::memcpy(data, matrix.constData(), 64);
    std::memcpy(data + 64, rest, sizeof rest);
    return true;
  }
  void updateSampledImage(RenderState& state, int binding, QSGTexture** texture, QSGMaterial* material, QSGMaterial*) override {
    if (binding != 1) return;
    *texture = static_cast<QuadMaterial*>(material)->texture.get();
    (*texture)->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
  }
};

QSGMaterialShader* QuadMaterial::createShader(QSGRendererInterface::RenderMode) const { return new QuadShader; }

class QuadNode : public QSGGeometryNode {
 public:
  QuadNode() : geometry_(attributes(), 0, 0, QSGGeometry::UnsignedIntType) {
    geometry_.setDrawingMode(QSGGeometry::DrawTriangles);
    geometry_.setVertexDataPattern(QSGGeometry::StreamPattern);
    setGeometry(&geometry_);
    setMaterial(&material_);
  }
  void show(const std::vector<const Quads*>& parts, size_t count, std::shared_ptr<QSGTexture> texture) {
    if (geometry_.vertexCount() != int(count * 4)) geometry_.allocate(int(count * 4), int(count * 6));
    auto* vertex = static_cast<Vertex*>(geometry_.vertexData());
    auto* index = geometry_.indexDataAsUInt();
    uint32_t first = 0;
    for (const auto* part : parts) {
      for (const auto& quad : *part) {
        const bool plain = quad.u == 0 && quad.v == 0;
        const float left = quad.x, top = quad.y, right = left + quad.width, bottom = top + quad.height;
        // The middle of the first pixel, or the edges of the character.
        const float u = plain ? 0.5f : quad.u, v = plain ? 0.5f : quad.v;
        const float uEnd = plain ? u : u + quad.width, vEnd = plain ? v : v + quad.height;
        *vertex++ = {left, top, u, v, quad.colour};
        *vertex++ = {right, top, uEnd, v, quad.colour};
        *vertex++ = {left, bottom, u, vEnd, quad.colour};
        *vertex++ = {right, bottom, uEnd, vEnd, quad.colour};
        for (const uint32_t corner : {0, 1, 2, 2, 1, 3}) *index++ = first + corner;
        first += 4;
      }
    }
    geometry_.markVertexDataDirty();
    geometry_.markIndexDataDirty();
    material_.texture = std::move(texture);
    markDirty(DirtyGeometry | DirtyMaterial);
  }

 private:
  QSGGeometry geometry_;
  QuadMaterial material_;
};

// For the software renderer, which cannot draw QuadNode.
QImage paint(const QImage& sheet, const std::vector<const Quads*>& parts, QSize size) {
  QImage out(size, QImage::Format_RGBA8888_Premultiplied);
  out.fill(0);
  for (const auto* part : parts) {
    for (const auto& quad : *part) {
      const bool plain = quad.u == 0 && quad.v == 0;
      const auto area = QRect(quad.x, quad.y, quad.width, quad.height) & out.rect();
      for (int y = area.top(); y <= area.bottom(); ++y) {
        auto* to = out.scanLine(y) + area.left() * 4;
        const auto* from = plain ? nullptr : sheet.constScanLine(quad.v + y - quad.y) + (quad.u + area.left() - quad.x) * 4;
        for (int x = 0; x < area.width(); ++x, to += 4) {
          Colour over = quad.colour;
          if (from) {
            for (int i = 0; i < 4; ++i) over[i] = uint8_t(from[x * 4 + i] * over[i] / 255);
          }
          for (int i = 0; i < 4; ++i) to[i] = uint8_t(over[i] + to[i] * (255 - over[3]) / 255);
        }
      }
    }
  }
  return out;
}

}  // namespace

bool GlyphSheet::use(const QFont& font, qreal ratio, QSize cell) {
  if (font == font_ && ratio == ratio_ && cell == cell_) return false;
  font_ = font;
  ratio_ = ratio;
  cell_ = cell;
  const QFontMetricsF metrics(font_);
  const auto pixels = [&](qreal value) { return int(std::round(value * ratio)); };
  thickness_ = std::max(1, pixels(metrics.lineWidth()));
  ascent_ = pixels(metrics.ascent());
  underline_ = std::min(pixels(metrics.ascent() + metrics.underlinePos()), cell.height() - thickness_);
  strikethrough_ = pixels(metrics.ascent() - metrics.strikeOutPos());
  // Room for a wide character that leans out of its cells.
  canvas_ = QImage(cell.width() * 4, cell.height() * 2, QImage::Format_RGBA8888_Premultiplied);
  clear();
  return true;
}

void GlyphSheet::clear() {
  image_ = QImage(std::max(kSheetWidth, canvas_.width() + kGap), std::max(kFirstHeight, canvas_.height() * 2), QImage::Format_RGBA8888_Premultiplied);
  image_.fill(0);
  std::memset(image_.bits(), 255, 4);
  x_ = 1 + kGap;
  y_ = 0;
  rowHeight_ = 1;
  full_ = false;
  changed_ = true;
  ascii_.fill({});
  others_.clear();
  curl_ = {};
}

// The painter starts at the top left corner of the character's cell.
GlyphSheet::Glyph GlyphSheet::draw(const std::function<void(QPainter&)>& paint) {
  const QPoint origin(cell_.width(), cell_.height() / 2);
  canvas_.fill(0);
  {
    QPainter painter(&canvas_);
    painter.translate(origin);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    paint(painter);
  }
  Glyph glyph;
  glyph.drawn = true;
  int left = canvas_.width(), right = -1, top = canvas_.height(), bottom = -1;
  for (int y = 0; y < canvas_.height(); ++y) {
    const auto* line = canvas_.constScanLine(y);
    for (int x = 0; x < canvas_.width(); ++x) {
      const auto* p = line + x * 4;
      if (!p[3]) continue;
      left = std::min(left, x);
      right = std::max(right, x);
      top = std::min(top, y);
      bottom = y;
      // White ink stays white, so anything else is a picture such as an emoji.
      if (p[0] != p[3] || p[1] != p[3] || p[2] != p[3]) glyph.coloured = true;
    }
  }
  if (right < 0) return glyph;
  const int width = right - left + 1, height = bottom - top + 1;
  if (x_ + width > image_.width()) {
    x_ = 0;
    y_ += rowHeight_ + kGap;
    rowHeight_ = 0;
  }
  if (y_ + height > image_.height()) {
    if (image_.height() >= kMaxHeight) {
      full_ = true;
      return {};
    }
    image_ = image_.copy(0, 0, image_.width(), image_.height() * 2);
  }
  for (int y = 0; y < height; ++y) {
    std::memcpy(image_.scanLine(y_ + y) + x_ * 4, canvas_.constScanLine(top + y) + left * 4, size_t(width) * 4);
  }
  glyph.x = int16_t(left - origin.x());
  glyph.y = int16_t(top - origin.y());
  glyph.u = uint16_t(x_);
  glyph.v = uint16_t(y_);
  glyph.width = uint16_t(width);
  glyph.height = uint16_t(height);
  x_ += width + kGap;
  rowHeight_ = std::max(rowHeight_, height);
  changed_ = true;
  return glyph;
}

void GlyphSheet::place(Quads& quads, int x, int y, const Glyph& glyph, Colour colour) const {
  if (!glyph.width) return;
  if (glyph.coloured) colour = {255, 255, 255, 255};
  quads.push_back({int16_t(x + glyph.x), int16_t(y + glyph.y), int16_t(glyph.width), int16_t(glyph.height), colour, glyph.u, glyph.v});
}

void GlyphSheet::add(Quads& quads, int x, int y, std::string_view text, int style, Colour colour) {
  const auto write = [&](QPainter& painter) {
    auto font = font_;
    if (style & Bold) font.setBold(true);
    if (style & Italic) font.setItalic(true);
    painter.scale(ratio_, ratio_);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(QPointF(0, ascent_ / ratio_), QString::fromUtf8(text.data(), qsizetype(text.size())));
  };
  if (text.size() == 1 && uint8_t(text[0]) < 128) {
    auto& glyph = ascii_[size_t(style) * 128 + uint8_t(text[0])];
    if (!glyph.drawn) glyph = draw(write);
    return place(quads, x, y, glyph, colour);
  }
  thread_local std::string key;
  key.assign(text).push_back(char(style));
  auto found = others_.find(std::string_view(key));
  if (found == others_.end()) {
    const auto glyph = draw(write);
    if (!glyph.drawn) return;
    found = others_.emplace(key, glyph).first;
  }
  place(quads, x, y, found->second, colour);
}

void GlyphSheet::addUnderline(Quads& quads, int x, int y, int kind, Colour colour) {
  const int width = cell_.width(), thick = thickness_;
  const auto line = [&](int from, int at, int length) {
    quads.push_back({int16_t(x + from), int16_t(y + at), int16_t(length), int16_t(thick), colour});
  };
  switch (kind) {
    case GHOSTTY_SGR_UNDERLINE_DOUBLE: {
      const int second = std::min(underline_ + 2 * thick, cell_.height() - thick);
      line(0, second - 2 * thick, width);
      line(0, second, width);
      break;
    }
    case GHOSTTY_SGR_UNDERLINE_CURLY:
      if (!curl_.drawn) {
        curl_ = draw([&](QPainter& painter) {
          const qreal swing = std::max(1.0, width / 7.0), middle = std::min<qreal>(underline_ + thick / 2.0, cell_.height() - swing - thick / 2.0);
          QPainterPath path({-qreal(width), middle});
          for (int i = -1; i < 2; ++i) {
            path.cubicTo((i + 0.33) * width, middle - 2 * swing, (i + 0.67) * width, middle + 2 * swing, (i + 1) * width, middle);
          }
          painter.setClipRect(0, 0, width, cell_.height());
          painter.strokePath(path, QPen(Qt::white, thick));
        });
      }
      place(quads, x, y, curl_, colour);
      break;
    case GHOSTTY_SGR_UNDERLINE_DOTTED:
      // An even number of dots and gaps joins up from one cell to the next.
      for (int dots = std::max(1, width / (2 * thick)), i = 0; i < dots; ++i) line(i * width / dots, underline_, std::min(thick, width));
      break;
    case GHOSTTY_SGR_UNDERLINE_DASHED:
      line(0, underline_, width / 4);
      line(width / 2, underline_, width / 4);
      break;
    default: line(0, underline_, width);
  }
}

void GlyphSheet::addStrikethrough(Quads& quads, int x, int y, Colour colour) const {
  quads.push_back({int16_t(x), int16_t(y + strikethrough_), int16_t(cell_.width()), int16_t(thickness_), colour});
}

void GlyphSheet::addOverline(Quads& quads, int x, int y, Colour colour) const {
  quads.push_back({int16_t(x), int16_t(y), int16_t(cell_.width()), int16_t(thickness_), colour});
}

std::shared_ptr<QSGTexture> GlyphSheet::texture(QQuickWindow* window) {
  if (std::exchange(changed_, false) || !texture_) {
    const QImage used(image_.constBits(), image_.width(), y_ + rowHeight_, image_.bytesPerLine(), image_.format());
    texture_.reset(window->createTextureFromImage(used.copy(), QQuickWindow::TextureHasAlphaChannel));
    texture_->setFiltering(QSGTexture::Nearest);
  }
  return texture_;
}

void QuadLayer::show(QQuickWindow* window, GlyphSheet& sheet, const std::vector<const Quads*>& parts, QSize size) {
  size_t count = 0;
  for (const auto* part : parts) count += part->size();
  const bool software = window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
  if (!count || software) {
    delete firstChild();
    if (!count) return;
  }
  if (software) {
    auto* node = window->createImageNode();
    node->setTexture(window->createTextureFromImage(paint(sheet.image(), parts, size)));
    node->setOwnsTexture(true);
    node->setRect(QRectF(QPointF(), size));
    return appendChildNode(node);
  }
  auto* node = static_cast<QuadNode*>(firstChild());
  if (!node) appendChildNode(node = new QuadNode);
  node->show(parts, count, sheet.texture(window));
}
