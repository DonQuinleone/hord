#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "core/terminal.h"

namespace hord {

enum class Frame : uint8_t {
  Input = 1,   // window to host: keys and pastes from the user
  Resize = 2,  // window to host: columns, rows, cell width, cell height
  Keep = 3,    // window to host: 1 to stay running when the window goes
  End = 4,     // window to host: hang up
  State = 5,   // host to window: bookmarks and a full snapshot
  Output = 6,  // host to window: bytes from the program
  Exit = 7,    // host to window: exit status
  Report = 8,  // window to host: mouse and focus reports
};

constexpr size_t kMaxFrame = 256 * 1024 * 1024;

struct Size {
  uint16_t columns = 80;
  uint16_t rows = 24;
  uint32_t cellWidth = 8;
  uint32_t cellHeight = 16;
};

void appendFrame(std::string& out, Frame type, std::string_view body);
std::string encodeSize(const Size& size);
bool decodeSize(std::string_view body, Size& size);
std::string encodeState(const Terminal& terminal);
std::unique_ptr<Terminal> decodeState(std::string_view body);

// Splits a byte stream into frames. Returns false if the stream is not valid.
class FrameReader {
 public:
  bool feed(std::string_view bytes, const std::function<void(Frame, std::string_view)>& handle);

 private:
  std::string pending_;
};

}  // namespace hord
