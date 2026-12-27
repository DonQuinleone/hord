#include "core/protocol.h"

namespace hord {
namespace {

constexpr uint32_t kHasStatus = 1u << 31;

void put32(std::string& out, uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>(value >> shift));
}

uint32_t take32(std::string_view& in) {
  uint32_t value = 0;
  for (int i = 0; i < 4; ++i) value |= static_cast<uint32_t>(static_cast<uint8_t>(in[i])) << (8 * i);
  in.remove_prefix(4);
  return value;
}

}  // namespace

void appendFrame(std::string& out, Frame type, std::string_view body) {
  put32(out, static_cast<uint32_t>(body.size()));
  out.push_back(static_cast<char>(type));
  out.append(body);
}

std::string encodeSize(const Size& size) {
  std::string out;
  put32(out, size.columns);
  put32(out, size.rows);
  put32(out, size.cellWidth);
  put32(out, size.cellHeight);
  return out;
}

bool decodeSize(std::string_view body, Size& size) {
  if (body.size() != 16) return false;
  const uint32_t columns = take32(body), rows = take32(body);
  if (columns == 0 || rows == 0 || columns > UINT16_MAX || rows > UINT16_MAX) return false;
  size = {static_cast<uint16_t>(columns), static_cast<uint16_t>(rows), take32(body), 0};
  size.cellHeight = take32(body);
  return true;
}

std::string encodeNumber(uint32_t number) {
  std::string out;
  put32(out, number);
  return out;
}

uint32_t decodeNumber(std::string_view body) { return body.size() == 4 ? take32(body) : 0; }

std::string encodeColours(const Colours& colours) {
  std::string out(1, colours.dark ? 1 : 0);
  const auto put = [&](GhosttyColorRgb c) {
    for (const uint8_t part : {c.r, c.g, c.b}) out.push_back(static_cast<char>(part));
  };
  put(colours.background);
  put(colours.foreground);
  put(colours.cursor);
  for (const auto& colour : colours.palette) put(colour);
  return out;
}

bool decodeColours(std::string_view body, Colours& colours) {
  if (body.size() != 1 + 3 * (3 + colours.palette.size())) return false;
  colours.dark = body.front() != 0;
  body.remove_prefix(1);
  const auto take = [&] {
    const GhosttyColorRgb c{static_cast<uint8_t>(body[0]), static_cast<uint8_t>(body[1]), static_cast<uint8_t>(body[2])};
    body.remove_prefix(3);
    return c;
  };
  colours.background = take();
  colours.foreground = take();
  colours.cursor = take();
  for (auto& colour : colours.palette) colour = take();
  return true;
}

std::string encodeState(const Terminal& terminal) {
  const auto marks = terminal.savedMarks();
  const auto snapshot = terminal.snapshot();
  std::string out;
  put32(out, static_cast<uint32_t>(marks.size()));
  for (const auto& mark : marks) {
    put32(out, mark.row);
    // Versions before 0.2 wrote only the column here.
    put32(out, mark.column | mark.kind << 16 | (mark.status ? kHasStatus : 0));
    if (mark.status) put32(out, static_cast<uint32_t>(*mark.status));
  }
  out.append(reinterpret_cast<const char*>(snapshot.data()), snapshot.size());
  return out;
}

std::unique_ptr<Terminal> decodeState(std::string_view body) {
  if (body.size() < 4) return nullptr;
  const uint32_t count = take32(body);
  if (body.size() / 8 < count) return nullptr;
  std::vector<SavedMark> marks;
  marks.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (body.size() < 8) return nullptr;
    const uint32_t row = take32(body), rest = take32(body);
    SavedMark mark{row, static_cast<uint16_t>(rest), static_cast<SavedMark::Kind>((rest & ~kHasStatus) >> 16)};
    if (rest & kHasStatus) {
      if (body.size() < 4) return nullptr;
      mark.status = static_cast<int32_t>(take32(body));
    }
    if (mark.kind > SavedMark::FilledEnd) return nullptr;
    marks.push_back(mark);
  }
  return std::make_unique<Terminal>(
      std::span(reinterpret_cast<const uint8_t*>(body.data()), body.size()), marks);
}

bool FrameReader::feed(std::string_view bytes, const std::function<void(Frame, std::string_view)>& handle) {
  pending_.append(bytes);
  std::string_view rest = pending_;
  while (rest.size() >= 5) {
    std::string_view header = rest;
    const uint32_t length = take32(header);
    if (length > kMaxFrame) return false;
    if (header.size() - 1 < length) break;
    handle(static_cast<Frame>(header.front()), header.substr(1, length));
    rest = header.substr(1 + length);
  }
  pending_.erase(0, pending_.size() - rest.size());
  return true;
}

}  // namespace hord
