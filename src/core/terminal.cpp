#include "core/terminal.h"

#include <algorithm>
#include <stdexcept>

namespace hord {
namespace {

constexpr size_t kScrollbackBytes = 128 * 1024 * 1024;
constexpr uint64_t kImageBytes = 256 * 1024 * 1024;
constexpr size_t kContinuationBytes = 1024 * 1024;
constexpr std::string_view kPasteStart = "\x1b[200~";
constexpr std::string_view kPasteEnd = "\x1b[201~";
constexpr std::string_view kKittyEnter = "\x1b[13u";
constexpr std::string_view kKittyInterrupt = "\x1b[99;5u";

void check(GhosttyResult result, const char* what) {
  if (result != GHOSTTY_SUCCESS) throw std::runtime_error(what);
}

bool blank(std::string_view text) {
  return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

}  // namespace

Terminal::Terminal(uint16_t columns, uint16_t rows) {
  check(ghostty_terminal_new(nullptr, &terminal_, columns, rows), "cannot create terminal");
  configure();
}

Terminal::Terminal(std::span<const uint8_t> snapshot, std::span<const SavedMark> marks) {
  GhosttySnapshotDecoder decoder = nullptr;
  check(ghostty_snapshot_decoder_new_buf(nullptr, &decoder, snapshot.data(), snapshot.size()),
        "cannot read snapshot");
  const auto result = ghostty_snapshot_decoder_decode(decoder, &terminal_);
  ghostty_snapshot_decoder_free(decoder);
  check(result, "snapshot is damaged");
  configure();
  for (const auto& mark : marks) {
    if (auto ref = track(GHOSTTY_POINT_TAG_SCREEN, mark.column, mark.row)) marks_.push_back(std::move(ref));
  }
}

Terminal::~Terminal() {
  marks_.clear();
  typing_.reset();
  ghostty_terminal_free(terminal_);
}

void Terminal::configure() {
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &kScrollbackBytes);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_CONTINUATION_MAX_BYTES, &kContinuationBytes);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &kImageBytes);
}

void Terminal::write(std::span<const uint8_t> output) {
  ghostty_terminal_vt_write(terminal_, output.data(), output.size());
}

void Terminal::resize(uint16_t columns, uint16_t rows, uint32_t cellWidth, uint32_t cellHeight) {
  check(ghostty_terminal_resize(terminal_, columns, rows, cellWidth, cellHeight), "cannot resize");
}

void Terminal::setColours(const Colours& colours) {
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &colours.background);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &colours.foreground);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &colours.cursor);
  std::array<GhosttyColorRgb, 256> palette;
  ghostty_color_palette_default(palette.data());
  std::copy(colours.palette.begin(), colours.palette.end(), palette.begin());
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, palette.data());
}

void Terminal::noteInput(std::string_view input) {
  if (get<GhosttyTerminalScreen>(GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) != GHOSTTY_TERMINAL_SCREEN_PRIMARY) {
    typing_.reset();
    return;
  }
  if (typing_ && typedElsewhere()) typing_.reset();
  while (!input.empty()) {
    if (input.starts_with(kPasteStart)) {
      pasting_ = true;
      input.remove_prefix(kPasteStart.size());
      continue;
    }
    if (input.starts_with(kPasteEnd)) {
      pasting_ = false;
      input.remove_prefix(kPasteEnd.size());
      continue;
    }
    const bool kittyEnter = input.starts_with(kKittyEnter);
    if (!pasting_ && (kittyEnter || input.front() == '\r')) {
      submit();
      input.remove_prefix(kittyEnter ? kKittyEnter.size() : 1);
      continue;
    }
    if (input.front() == '\x03' || input.starts_with(kKittyInterrupt)) {
      typing_.reset();
      input.remove_prefix(input.front() == '\x03' ? 1 : kKittyInterrupt.size());
      continue;
    }
    if (!typing_) {
      const auto at = cursor();
      typing_ = track(GHOSTTY_POINT_TAG_SCREEN, at.x, at.y);
      typingColumn_ = at.x;
    }
    input.remove_prefix(1);
  }
}

// Whether the typing so far answered a program that reads single keys, such as
// one that asks "y/n", and the shell has since shown a new prompt.
bool Terminal::typedElsewhere() const {
  const auto at = position(typing_);
  const auto marks = entered();
  if (!at || marks.empty() || firstRow(cursor().y) <= at->y) return false;
  const auto prompt = lineBefore(marks.back());
  const auto before = lineBefore(*at);
  const auto current = lineBefore(cursor());
  if (prompt.empty() || blank(current) || current.back() != prompt.back()) return false;
  return blank(before) || before.back() != prompt.back();
}

void Terminal::submit() {
  if (!typing_) return;
  // The shell moved the line, for example when the screen was cleared.
  const auto at = position(typing_);
  if (!at || blank(text(*at, cursor()))) {
    typing_ = track(GHOSTTY_POINT_TAG_SCREEN, typingColumn_, firstRow(cursor().y));
  }
  std::erase_if(marks_, [](const Tracked& mark) { return !ghostty_tracked_grid_ref_has_value(mark.get()); });
  marks_.push_back(std::move(typing_));
}

Terminal::Tracked Terminal::track(GhosttyPointTag tag, uint16_t x, uint32_t y) const {
  GhosttyPoint point{};
  point.tag = tag;
  point.value.coordinate = {x, y};
  GhosttyTrackedGridRef ref = nullptr;
  if (ghostty_terminal_grid_ref_track(terminal_, point, &ref) != GHOSTTY_SUCCESS) return nullptr;
  return Tracked(ref);
}

std::optional<GhosttyPointCoordinate> Terminal::position(const Tracked& mark) const {
  GhosttyPointCoordinate at{};
  if (ghostty_tracked_grid_ref_point(mark.get(), GHOSTTY_POINT_TAG_SCREEN, &at) != GHOSTTY_SUCCESS) return {};
  return at;
}

bool Terminal::rowFlag(uint32_t row, GhosttyRowData flag) const {
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = {0, row};
  GhosttyGridRef ref{};
  GhosttyRow data{};
  bool value = false;
  if (ghostty_terminal_grid_ref(terminal_, point, &ref) != GHOSTTY_SUCCESS) return false;
  if (ghostty_grid_ref_row(&ref, &data) != GHOSTTY_SUCCESS) return false;
  ghostty_row_get(data, flag, &value);
  return value;
}

uint32_t Terminal::firstRow(uint32_t row) const {
  while (row > 0 && rowFlag(row, GHOSTTY_ROW_DATA_WRAP_CONTINUATION)) --row;
  return row;
}

uint32_t Terminal::lastRow(uint32_t row) const {
  while (rowFlag(row, GHOSTTY_ROW_DATA_WRAP)) ++row;
  return row;
}

GhosttyPointCoordinate Terminal::cursor() const {
  return {get<uint16_t>(GHOSTTY_TERMINAL_DATA_CURSOR_X),
          static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS)) +
              get<uint16_t>(GHOSTTY_TERMINAL_DATA_CURSOR_Y)};
}

std::string Terminal::text(GhosttyPointCoordinate from, GhosttyPointCoordinate to) const {
  GhosttySelection selection{};
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = from;
  if (ghostty_terminal_grid_ref(terminal_, point, &selection.start) != GHOSTTY_SUCCESS) return {};
  point.value.coordinate = to;
  if (ghostty_terminal_grid_ref(terminal_, point, &selection.end) != GHOSTTY_SUCCESS) return {};
  return text(selection);
}

std::string Terminal::selectedText() const {
  GhosttySelection selection{};
  if (ghostty_terminal_get(terminal_, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) != GHOSTTY_SUCCESS) return {};
  return text(selection);
}

std::string Terminal::text(const GhosttySelection& selection) const {
  GhosttyFormatter formatter = nullptr;
  if (ghostty_formatter_terminal_new(nullptr, &formatter, terminal_) != GHOSTTY_SUCCESS) return {};
  const bool unwrap = true;
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
  ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection);
  uint8_t* bytes = nullptr;
  size_t length = 0;
  std::string result;
  if (ghostty_formatter_format_alloc(formatter, nullptr, &bytes, &length) == GHOSTTY_SUCCESS) {
    result.assign(reinterpret_cast<const char*>(bytes), length);
    ghostty_free(nullptr, bytes, length);
  }
  ghostty_formatter_free(formatter);
  return result;
}

std::string Terminal::lineBefore(GhosttyPointCoordinate at) const {
  const uint32_t first = firstRow(at.y);
  if (at.x > 0) return text({0, first}, {static_cast<uint16_t>(at.x - 1), at.y});
  if (at.y == first) return {};
  return text({0, first}, {static_cast<uint16_t>(get<uint16_t>(GHOSTTY_TERMINAL_DATA_COLS) - 1), at.y - 1});
}

// Bookmarks whose typing was echoed. A password prompt echoes nothing, so it
// never splits the output of the command that asked for it. This is decided
// when read because a slow link may echo after Enter is pressed.
bool Terminal::echoed(GhosttyPointCoordinate at) const {
  return !blank(text(at, {static_cast<uint16_t>(get<uint16_t>(GHOSTTY_TERMINAL_DATA_COLS) - 1), lastRow(at.y)}));
}

std::vector<GhosttyPointCoordinate> Terminal::entered() const {
  std::vector<GhosttyPointCoordinate> result;
  for (const auto& mark : marks_) {
    const auto at = position(mark);
    if (!at || (!result.empty() && at->y <= result.back().y)) continue;
    if (echoed(*at)) result.push_back(*at);
  }
  return result;
}

std::vector<Command> Terminal::commands() const {
  const uint16_t lastColumn = get<uint16_t>(GHOSTTY_TERMINAL_DATA_COLS) - 1;
  std::vector<Command> result;
  for (const auto& at : entered()) {
    const auto last = lastRow(at.y);
    result.push_back({firstRow(at.y), at, last, text(at, {lastColumn, last})});
  }
  return result;
}

uint32_t Terminal::endRow(const std::vector<GhosttyPointCoordinate>& marks, size_t command) const {
  if (command + 1 < marks.size()) return firstRow(marks[command + 1].y);
  // Leave out the cursor's row when it is the next prompt, but keep it when
  // the command is still running and part way through a line.
  const auto at = marks[command];
  const uint32_t row = firstRow(cursor().y);
  if (row > at.y) {
    const auto prompt = lineBefore(at);
    const auto current = lineBefore(cursor());
    if (blank(current) || (!prompt.empty() && prompt.back() == current.back())) return row;
  }
  return cursor().y + 1;
}

uint32_t Terminal::endRow(size_t command) const {
  const auto marks = entered();
  return command < marks.size() ? endRow(marks, command) : 0;
}

bool Terminal::busy() const {
  std::optional<GhosttyPointCoordinate> last;
  for (auto mark = marks_.rbegin(); !last && mark != marks_.rend(); ++mark) {
    if (const auto at = position(*mark); at && echoed(*at)) last = at;
  }
  if (!last) return false;
  if (get<GhosttyTerminalScreen>(GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) != GHOSTTY_TERMINAL_SCREEN_PRIMARY) return true;
  const auto prompt = lineBefore(*last);
  const auto current = lineBefore(cursor());
  return firstRow(cursor().y) <= last->y || blank(current) || prompt.empty() || prompt.back() != current.back();
}

std::string Terminal::output(size_t command, bool includeCommand) const {
  const auto marks = entered();
  if (command >= marks.size()) return {};
  const uint32_t begin = includeCommand ? firstRow(marks[command].y) : lastRow(marks[command].y) + 1;
  const uint32_t end = endRow(marks, command);
  if (end <= begin) return {};
  return text({0, begin}, {static_cast<uint16_t>(get<uint16_t>(GHOSTTY_TERMINAL_DATA_COLS) - 1), end - 1});
}

std::vector<uint8_t> Terminal::snapshot() const {
  uint8_t* bytes = nullptr;
  size_t length = 0;
  check(ghostty_snapshot_encode_alloc(terminal_, nullptr, &bytes, &length), "cannot save terminal");
  std::vector<uint8_t> result(bytes, bytes + length);
  ghostty_free(nullptr, bytes, length);
  return result;
}

std::vector<SavedMark> Terminal::savedMarks() const {
  std::vector<SavedMark> result;
  for (const auto& mark : marks_) {
    if (const auto at = position(mark)) result.push_back({at->y, at->x});
  }
  return result;
}

}  // namespace hord
