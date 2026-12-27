#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "core/terminal.h"

namespace hord {

enum class Frame : uint8_t {
  // The host sends these two back in order with the output, so both copies of
  // the terminal see the same history.
  Input = 1,   // keys and pastes from the user
  Resize = 2,  // columns, rows, cell width, cell height
  Keep = 3,    // window to host: 1 to stay running when the window goes
  End = 4,     // window to host: hang up
  State = 5,   // host to window: bookmarks and a full snapshot
  Output = 6,  // host to window: bytes from the program
  Exit = 7,    // host to window: exit status
  Report = 8,  // window to host: mouse and focus reports
  Colours = 9,  // window to host: the theme, for programs that ask
  Program = 10,  // host to window: the process id of what it runs
};

// Room for a snapshot with a full history and both screens' pictures.
constexpr size_t kMaxFrame = 1024 * 1024 * 1024;

struct Size {
  uint16_t columns = 80;
  uint16_t rows = 24;
  uint32_t cellWidth = 8;
  uint32_t cellHeight = 16;
  bool operator==(const Size&) const = default;
};

void appendFrame(std::string& out, Frame type, std::string_view body);
std::string encodeSize(const Size& size);
bool decodeSize(std::string_view body, Size& size);
std::string encodeNumber(uint32_t number);
uint32_t decodeNumber(std::string_view body);
std::string encodeColours(const Colours& colours);
bool decodeColours(std::string_view body, Colours& colours);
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
