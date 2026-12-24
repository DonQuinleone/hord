#include "core/png.h"

#include <ghostty/vt.h>
#include <png.h>

namespace hord {
namespace {

constexpr size_t kMaxPixelBytes = 400 * 1024 * 1024;

bool decode(void*, const GhosttyAllocator* allocator, const uint8_t* data, size_t length, GhosttySysImage* out) {
  png_image image{};
  image.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&image, data, length)) return false;
  image.format = PNG_FORMAT_RGBA;
  if (static_cast<size_t>(image.width) * image.height > kMaxPixelBytes / 4) {
    png_image_free(&image);
    return false;
  }
  const size_t size = PNG_IMAGE_SIZE(image);
  auto* pixels = ghostty_alloc(allocator, size);
  if (!pixels) {
    png_image_free(&image);
    return false;
  }
  if (!png_image_finish_read(&image, nullptr, pixels, 0, nullptr)) {
    ghostty_free(allocator, pixels, size);
    return false;
  }
  out->width = image.width;
  out->height = image.height;
  out->data = pixels;
  out->data_len = size;
  return true;
}

}  // namespace

void installPngDecoder() {
  const GhosttySysDecodePngFn callback = decode;
  ghostty_sys_set(GHOSTTY_SYS_OPT_DECODE_PNG, reinterpret_cast<const void*>(callback));
}

}  // namespace hord
