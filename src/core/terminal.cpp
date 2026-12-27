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

// Tells a prompt from a question such as "Continue? [y/N]".
bool endsLikePrompt(std::string_view line) {
  const auto last = line.find_last_not_of(' ');
  if (last == std::string_view::npos) return false;
  line = line.substr(0, last + 1);
  for (const std::string_view sign : {"$", "#", "%", ">", "❯", "➜", "»", "λ"}) {
    if (line.ends_with(sign)) return true;
  }
  return false;
}

bool before(GhosttyPointCoordinate a, GhosttyPointCoordinate b) { return a.y != b.y ? a.y < b.y : a.x < b.x; }

// The most prompts to compare, and the most lines one can have above the line
// that is typed on.
constexpr size_t kCompared = 8;
constexpr uint32_t kMaxAbove = 4;

}  // namespace

Terminal::Terminal(uint16_t columns, uint16_t rows) {
  check(ghostty_terminal_new(nullptr, &terminal_, columns, rows), "cannot create terminal");
  // Characters made of several, such as flags and most families, stay whole.
  const GhosttyTerminalModeConfig clusters{GHOSTTY_MODE_GRAPHEME_CLUSTER, true};
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_MODE_DEFAULT, &clusters);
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
  Entry entry;
  const auto store = [&] {
    if (const auto at = position(entry.typed)) entry.before = lineBefore(*at);
    if (entry.typed && (entry.output || entry.kind != Entry::Shell)) entries_.push_back(std::move(entry));
    else if (entry.typed || entry.prompt) next_ = std::move(entry);
    entry = {};
  };
  for (const auto& mark : marks) {
    auto ref = track(GHOSTTY_POINT_TAG_SCREEN, mark.column, mark.row);
    switch (mark.kind) {
      case SavedMark::Typed:
      case SavedMark::Nested:
        store();
        entry.kind = mark.kind == SavedMark::Typed ? Entry::Keys : Entry::Nested;
        entry.typed = std::move(ref);
        break;
      case SavedMark::Prompt:
        store();
        entry.kind = Entry::Shell;
        entry.prompt = std::move(ref);
        break;
      case SavedMark::ShellTyped: entry.typed = std::move(ref); break;
      case SavedMark::Output: entry.output = std::move(ref); break;
      case SavedMark::End:
      case SavedMark::FilledEnd:
        entry.end = std::move(ref);
        entry.filled = mark.kind == SavedMark::FilledEnd;
        entry.status = mark.status;
        break;
    }
  }
  store();
  const auto last = std::find_if(entries_.rbegin(), entries_.rend(), [](const Entry& e) { return e.kind == Entry::Shell; });
  marked_ = next_.typed || last != entries_.rend();
  running_ = !next_.typed && last != entries_.rend() && !last->end;
}

Terminal::~Terminal() {
  entries_.clear();
  typing_.reset();
  next_ = {};
  ghostty_terminal_free(terminal_);
}

void Terminal::configure() {
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &kScrollbackBytes);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_CONTINUATION_MAX_BYTES, &kContinuationBytes);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &kImageBytes);
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_USERDATA, this);
  const GhosttyTerminalSemanticPromptFn report = [](GhosttyTerminal, void* self, const GhosttyTerminalSemanticPrompt* event) {
    static_cast<Terminal*>(self)->shellReported(*event);
  };
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_SEMANTIC_PROMPT, reinterpret_cast<const void*>(report));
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

void Terminal::setCursorShape(GhosttyCursorStyle shape) {
  ghostty_terminal_set(terminal_, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &shape);
}

void Terminal::settle() {
  const auto send = [this](std::string_view bytes) { write({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}); };
  if (get<GhosttyTerminalScreen>(GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) != GHOSTTY_TERMINAL_SCREEN_PRIMARY) send("\x18\x1b[?1049l");
  const auto at = cursor();
  // Margins, modes, mouse and focus reports, pasting, keyboard protocols,
  // cursor, style, character set, link, title and colours.
  send("\x18\x1b[?69l\x1b[r\x1b[?6l\x1b[?7h\x1b[?25h\x1b[?1l\x1b>\x1b[4l\x1b[20l\x1b[?5l"
       "\x1b[?9l\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?1005l\x1b[?1006l\x1b[?1015l\x1b[?1016l\x1b[?1004l"
       "\x1b[?2004l\x1b[?2026l\x1b[?2031l\x1b[?2048l\x1b[<99u\x1b[>4;0m\x1b[0 q\x1b[0m\x1b(B\x0f"
       "\x1b]8;;\x1b\\\x1b]2;\x1b\\\x1b]104\x1b\\\x1b]110\x1b\\\x1b]111\x1b\\\x1b]112\x1b\\");

  const auto scrolled = static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS));
  const auto moveTo = [&](uint32_t row, uint16_t column = 0) {
    send("\x1b[" + std::to_string(row - scrolled + 1) + ";" + std::to_string(column + 1) + "H");
  };
  moveTo(at.y, at.x);
  // The new prompt takes the place of one that nothing was typed at.
  std::optional<uint32_t> prompt;
  if (const auto start = position(next_.prompt), typed = position(next_.typed); start && typed) {
    if (typed->x == at.x && typed->y == at.y) prompt = start->y;
  } else if (const auto known = places(); !known.empty() && !marked_ && !typing_ && !busy()) {
    prompt = end(known, known.size() - 1).y;
  }
  if (prompt && *prompt >= scrolled) {
    moveTo(*prompt);
    send("\x1b[J");
  } else {
    const uint32_t row = used() - 1;
    moveTo(row);
    if (!blank(text({0, row}, {lastColumn(), row}))) send("\r\n");
  }
  next_ = {};
  typing_.reset();
  if (running_) endCommand({});
  send("\x1b]133;D\x1b\\");
}

void Terminal::shellReported(const GhosttyTerminalSemanticPrompt& event) {
  if (get<GhosttyTerminalScreen>(GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) != GHOSTTY_TERMINAL_SCREEN_PRIMARY) return;
  switch (event.kind) {
    case GHOSTTY_SEMANTIC_PROMPT_PROMPT_START:
      secondary_ = event.prompt_kind != GHOSTTY_SEMANTIC_PROMPT_PROMPT_PRIMARY;
      if (secondary_) break;
      // A shell on another host has started its own prompt, or this one did
      // not say that the command had ended.
      if (running_) endCommand({});
      marked_ = true;
      next_ = {};
      next_.kind = Entry::Shell;
      next_.prompt = trackCursor();
      break;
    case GHOSTTY_SEMANTIC_PROMPT_INPUT_START:
      if (secondary_ || running_) break;
      next_.kind = Entry::Shell;
      next_.typed = trackCursor();
      typing_.reset();
      break;
    case GHOSTTY_SEMANTIC_PROMPT_OUTPUT_START:
      if (running_) break;
      // Some shells leave out where typing starts, but the keys show it.
      if (!next_.typed && !entries_.empty() && entries_.back().kind == Entry::Keys) {
        next_.typed = std::move(entries_.back().typed);
        entries_.pop_back();
      }
      if (!next_.typed) break;
      next_.kind = Entry::Shell;
      next_.output = trackCursor();
      if (const auto at = position(next_.typed)) next_.before = lineBefore(*at);
      forgetErased();
      entries_.push_back(std::move(next_));
      next_ = {};
      typing_.reset();
      running_ = marked_ = true;
      break;
    case GHOSTTY_SEMANTIC_PROMPT_COMMAND_END:
      if (running_) endCommand(event.has_exit_code ? std::optional(event.exit_code) : std::nullopt);
      // The status can follow in a second report.
      else if (event.has_exit_code && !next_.prompt && !entries_.empty() && !entries_.back().status) entries_.back().status = event.exit_code;
      break;
    default: break;
  }
}

void Terminal::endCommand(std::optional<int32_t> status) {
  running_ = false;
  typing_.reset();
  // An empty cell can move when the window is resized, so mark the last
  // character when the output ends part way through a line.
  auto at = cursor();
  const bool filled = at.x > 0;
  if (filled && !get<bool>(GHOSTTY_TERMINAL_DATA_CURSOR_PENDING_WRAP)) --at.x;
  const auto finish = [&](Entry& entry) {
    if (entry.end) return;
    entry.end = track(GHOSTTY_POINT_TAG_SCREEN, at.x, at.y);
    entry.filled = filled;
  };
  if (!entries_.empty()) finish(entries_.back());
  for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
    if (entry->kind != Entry::Shell) continue;
    finish(*entry);
    entry->status = status;
    break;
  }
}

void Terminal::noteInput(std::string_view input) {
  // At a prompt the shell has marked, it also reports what is typed.
  if (!running_ && position(next_.typed)) return;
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
      typing_ = trackCursor();
      typingColumn_ = cursor().x;
    }
    input.remove_prefix(1);
  }
}

// Whether the typing so far answered a program that reads single keys, such as
// one that asks "y/n", and the shell has since shown a new prompt.
bool Terminal::typedElsewhere() const {
  const auto at = position(typing_);
  const auto last = newest();
  if (!at || !last || firstRow(cursor().y) <= at->y) return false;
  const auto& prompt = last->before;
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
  forgetErased();
  Entry entry;
  entry.kind = running_ ? Entry::Nested : Entry::Keys;
  entry.typed = std::move(typing_);
  if (const auto from = position(entry.typed)) entry.before = lineBefore(*from);
  entries_.push_back(std::move(entry));
}

void Terminal::forgetErased() {
  const auto scrolled = get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS);
  bool sure = false;
  for (auto entry = entries_.rbegin(); entry != entries_.rend() && !sure; ++entry) {
    const auto at = position(entry->typed);
    if (at && erased(*entry, *at)) entry->typed.reset();
    // Nothing above the screen can be erased, and the rest was looked at before.
    else sure = at && at->y < scrolled;
  }
  std::erase_if(entries_, [](const Entry& entry) { return !entry.typed || !ghostty_tracked_grid_ref_has_value(entry.typed.get()); });
}

Terminal::Tracked Terminal::trackCursor() const {
  const auto at = cursor();
  return track(GHOSTTY_POINT_TAG_SCREEN, at.x, at.y);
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
  if (!mark) return {};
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

GhosttyCell Terminal::cell(GhosttyPointCoordinate at, GhosttyStyle* style) const {
  GhosttyPoint point{};
  point.tag = GHOSTTY_POINT_TAG_SCREEN;
  point.value.coordinate = at;
  GhosttyGridRef ref{};
  GhosttyCell result{};
  if (ghostty_terminal_grid_ref(terminal_, point, &ref) != GHOSTTY_SUCCESS) return result;
  ghostty_grid_ref_cell(&ref, &result);
  if (style) ghostty_grid_ref_style(&ref, style);
  return result;
}

bool Terminal::isInput(GhosttyPointCoordinate at) const {
  GhosttyCellSemanticContent content{};
  ghostty_cell_get(cell(at), GHOSTTY_CELL_DATA_SEMANTIC_CONTENT, &content);
  return content == GHOSTTY_CELL_SEMANTIC_INPUT;
}

bool Terminal::echoed(GhosttyPointCoordinate at) const { return !blank(text(at, {lastColumn(), lastRow(at.y)})); }

// Whether typing started after something that ends like a prompt.
bool Terminal::atPromptLike(GhosttyPointCoordinate typed) const { return endsLikePrompt(lineBefore(typed)); }

// Whether an entry is still on screen and is a command. A password prompt
// echoes nothing, so it never splits the output of the command that asked for
// it. This is decided when read because a slow link may echo after Enter is
// pressed.
bool Terminal::shows(const Entry& entry, GhosttyPointCoordinate at) const {
  return echoed(at) && (entry.kind != Entry::Nested || atPromptLike(at));
}

// How many lines the prompt has above the one that is typed on. Nothing marks
// them, so they are the lines that start in the same way above every prompt.
uint32_t Terminal::rowsAbove(const std::vector<Place>& places) const {
  if (places.empty()) return 0;
  const auto sign = lineBefore(places.back().typed);
  if (blank(sign)) return 0;
  std::vector<uint32_t> rows;
  if (const auto now = lineBefore(cursor()); !blank(now) && now.back() == sign.back()) rows.push_back(firstRow(cursor().y));
  for (auto place = places.rbegin(); place != places.rend() && rows.size() < kCompared; ++place) {
    const auto prompt = lineBefore(place->typed);
    if (place->entry->kind == Entry::Shell || prompt.empty() || prompt.back() != sign.back()) break;
    const uint32_t row = firstRow(place->typed.y);
    if (rows.empty() || rows.back() != row) rows.push_back(row);
  }
  if (rows.size() < 2) return 0;

  struct Start {
    std::string word;
    GhosttyStyle style{};
  };
  uint32_t above = 0;
  while (above < kMaxAbove) {
    std::optional<Start> first;
    bool sameWord = true, sameStyle = true;
    for (auto& row : rows) {
      if (row == 0) return above;
      row = firstRow(row - 1);
      const auto line = text({0, row}, {lastColumn(), row});
      const auto from = line.find_first_not_of(' ');
      if (from == std::string::npos) return above;
      Start start{line.substr(from, line.find(' ', from) - from)};
      cell({static_cast<uint16_t>(from), row}, &start.style);
      if (!first) first = start;
      const auto &a = start.style.fg_color, &b = first->style.fg_color;
      sameWord = sameWord && start.word == first->word;
      sameStyle = sameStyle && a.tag != GHOSTTY_STYLE_COLOR_NONE && a.tag == b.tag && a.value.rgb.r == b.value.rgb.r &&
                  a.value.rgb.g == b.value.rgb.g && a.value.rgb.b == b.value.rgb.b && start.style.flags == first->style.flags;
    }
    // Two prompts are few, so they have to agree in both ways.
    if (rows.size() < 3 ? !(sameWord && sameStyle) : !(sameWord || sameStyle)) return above;
    ++above;
  }
  return above;
}

std::vector<Terminal::Place> Terminal::places(uint32_t enough) const {
  std::vector<Place> result;
  const uint32_t bottom = cursor().y;
  const auto scrolled = get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS);
  uint32_t limit = UINT32_MAX;
  if (const auto prompt = position(next_.prompt); prompt && !running_) limit = prompt->y;
  bool sure = false;
  // The newest first: whatever they cover, for example after the screen was
  // cleared, is gone.
  for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
    const auto at = position(entry->typed);
    if (!at || at->y >= limit || (!sure && erased(*entry, *at))) continue;
    sure = sure || at->y < scrolled;
    if (!shows(*entry, *at)) continue;
    limit = at->y;
    Place place{&*entry, *at, firstRow(at->y), lastRow(at->y), {}};
    place.output = {0, place.lastRow + 1};
    if (const auto prompt = position(entry->prompt); prompt && prompt->y < place.row) place.row = prompt->y;
    if (const auto output = position(entry->output); output && before(*at, *output)) {
      place.output = *output;
      place.lastRow = output->x == 0 ? output->y - 1 : output->y;
    }
    result.push_back(place);
    if (result.size() > kCompared && bottom > place.row && bottom - place.row >= enough) break;
  }
  std::reverse(result.begin(), result.end());
  if (const auto above = rowsAbove(result)) {
    const auto sign = lineBefore(result.back().typed).back();
    for (size_t i = 0; i < result.size(); ++i) {
      auto& place = result[i];
      const auto prompt = lineBefore(place.typed);
      if (place.entry->kind == Entry::Shell || prompt.empty() || prompt.back() != sign) continue;
      const uint32_t floor = i > 0 ? result[i - 1].lastRow + 1 : 0;
      for (uint32_t row = 0; row < above && place.row > floor; ++row) place.row = std::max(floor, firstRow(place.row - 1));
    }
  }
  return result;
}

std::string Terminal::typedText(const Place& place) const {
  if (place.entry->kind != Entry::Shell || !isInput(place.typed)) return text(place.typed, {lastColumn(), place.lastRow});
  // Leave out what the shell put around it, such as a prompt on the right.
  std::string result;
  for (uint32_t row = place.typed.y; row <= place.lastRow; ++row) {
    if (row > place.typed.y && !rowFlag(row, GHOSTTY_ROW_DATA_WRAP_CONTINUATION)) result += '\n';
    for (uint32_t x = row == place.typed.y ? place.typed.x : 0; x <= lastColumn(); ++x) {
      if (!isInput({static_cast<uint16_t>(x), row})) continue;
      const uint32_t from = x;
      while (x < lastColumn() && isInput({static_cast<uint16_t>(x + 1), row})) ++x;
      result += text({static_cast<uint16_t>(from), row}, {static_cast<uint16_t>(x), row});
    }
  }
  return result;
}

const Terminal::Entry* Terminal::newest() const {
  for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
    const auto at = position(entry->typed);
    if (at && !erased(*entry, *at) ? shows(*entry, *at) : endsLikePrompt(entry->before)) return &*entry;
  }
  return nullptr;
}

std::vector<Command> Terminal::commands(size_t first, size_t count) const {
  const auto known = places();
  std::vector<Command> result;
  for (size_t i = first; i < known.size() && i - first < count; ++i) {
    const auto& place = known[i];
    const auto to = end(known, i);
    result.push_back({place.row, place.typed, place.lastRow, to.x > 0 ? to.y + 1 : to.y, typedText(place), place.entry->status});
  }
  return result;
}

GhosttyPointCoordinate Terminal::end(const std::vector<Place>& places, size_t command) const {
  const auto& place = places[command];
  std::optional<GhosttyPointCoordinate> result;
  if (command + 1 < places.size()) result = {0, places[command + 1].row};
  if (auto marked = position(place.entry->end)) {
    if (place.entry->filled) ++marked->x;
    if (!result || before(*marked, *result)) result = marked;
  }
  if (result) return *result;
  // Leave out the next prompt, but keep the cursor's row when the command is
  // still running and part way through a line.
  const uint32_t row = firstRow(cursor().y);
  if (place.entry->kind != Entry::Shell && row > place.typed.y) {
    const auto prompt = lineBefore(place.typed);
    const auto current = lineBefore(cursor());
    if (!prompt.empty() && !current.empty() && prompt.back() == current.back()) {
      uint32_t first = row;
      for (uint32_t above = rowsAbove(places); above > 0 && first > place.lastRow + 1; --above) first = firstRow(first - 1);
      return {0, first};
    }
    if (blank(current)) return {0, row};
  }
  return {0, cursor().y + 1};
}

uint32_t Terminal::used() const {
  const uint32_t at = cursor().y;
  uint32_t row = static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_TOTAL_ROWS)) - 1;
  if (row > at && blank(text({0, at + 1}, {lastColumn(), row}))) return at + 1;
  while (row > at && blank(text({0, row}, {lastColumn(), row}))) --row;
  return row + 1;
}

std::vector<Rows> Terminal::newestFirst(uint32_t enough) const {
  const auto known = places(enough);
  const auto scrolled = static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS));
  const auto total = static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_TOTAL_ROWS));
  const uint32_t bottom = used();
  std::vector<Rows> result;
  uint32_t to = bottom;
  const auto add = [&](uint32_t from) {
    if (from >= to) return;
    result.push_back({from, to});
    // A cleared screen stays clear below what has been written since.
    if (from == scrolled && scrolled > 0 && bottom < total) result.push_back({bottom, total});
    to = from;
  };

  const bool working = busy();
  if (known.empty()) {
    if (const auto prompt = position(next_.prompt); prompt && !working) add(prompt->y);
  } else if (!working || known.back().entry != &entries_.back()) {
    const auto after = end(known, known.size() - 1);
    uint32_t start = after.x > 0 ? after.y + 1 : after.y;
    if (const auto prompt = position(next_.prompt); prompt && !working) start = prompt->y;
    // A program that cleared the screen took its command line with it.
    if (working) start = std::max(start, scrolled);
    add(std::clamp(start, known.back().lastRow + 1, std::max(known.back().lastRow + 1, cursor().y)));
  }
  for (auto place = known.rbegin(); place != known.rend(); ++place) add(place->row);
  add(0);
  return result;
}

std::optional<int32_t> Terminal::lastStatus() const {
  const auto last = std::find_if(entries_.rbegin(), entries_.rend(), [](const Entry& entry) { return entry.kind == Entry::Shell; });
  return last == entries_.rend() ? std::nullopt : last->status;
}

bool Terminal::busy() const {
  if (marked_ && !running_) return false;
  // Inside an SSH session, the prompt there shows whether it is waiting.
  if (running_ && entries_.back().kind == Entry::Shell) return true;
  const auto last = newest();
  if (!last) return false;
  if (get<GhosttyTerminalScreen>(GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) != GHOSTTY_TERMINAL_SCREEN_PRIMARY) return true;
  const auto& prompt = last->before;
  const auto current = lineBefore(cursor());
  const auto at = position(last->typed);
  const bool onItsLine = at && !erased(*last, *at) && firstRow(cursor().y) == firstRow(at->y);
  return onItsLine || blank(current) || prompt.empty() || prompt.back() != current.back();
}

std::string Terminal::output(size_t command, bool includeCommand) const {
  const auto known = places();
  if (command >= known.size()) return {};
  const auto from = includeCommand ? GhosttyPointCoordinate{0, known[command].row} : known[command].output;
  auto to = end(known, command);
  if (!before(from, to)) return {};
  if (to.x > 0) --to.x;
  else to = {lastColumn(), to.y - 1};
  auto result = text(from, to);
  result.erase(result.find_last_not_of('\n') + 1);
  return result;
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
  const auto save = [&](const Entry& entry) {
    const auto add = [&](const Tracked& mark, SavedMark::Kind kind) {
      if (const auto at = position(mark)) result.push_back({at->y, at->x, kind, {}});
    };
    if (entry.kind != Entry::Shell) return add(entry.typed, entry.kind == Entry::Keys ? SavedMark::Typed : SavedMark::Nested);
    const auto start = position(entry.prompt) ? position(entry.prompt) : position(entry.typed);
    if (!start) return;
    result.push_back({start->y, start->x, SavedMark::Prompt, {}});
    add(entry.typed, SavedMark::ShellTyped);
    add(entry.output, SavedMark::Output);
    add(entry.end, entry.filled ? SavedMark::FilledEnd : SavedMark::End);
    if (position(entry.end)) result.back().status = entry.status;
  };
  for (const auto& entry : entries_) {
    if (const auto at = position(entry.typed); at && !erased(entry, *at)) save(entry);
  }
  save(next_);
  return result;
}

}  // namespace hord
