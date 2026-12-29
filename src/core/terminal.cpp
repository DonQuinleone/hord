#include "core/terminal.h"

#include <algorithm>
#include <array>
#include <unordered_set>
#include <utility>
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

constexpr std::array<std::u32string_view, 3> kSchemes = {U"https://", U"http://", U"mailto:"};
// The most rows an address can go on for.
constexpr uint32_t kLinkRows = 32;
// The widest margin of a program that breaks lines itself.
constexpr size_t kMargin = 8;

bool among(char32_t c, std::u32string_view list) { return list.find(c) != std::u32string_view::npos; }
bool digit(char32_t c) { return c >= '0' && c <= '9'; }
bool letterOrDigit(char32_t c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool empty(char32_t c) { return c == 0 || c == ' '; }
// What programs draw between panes.
bool border(char32_t c) { return c == '|' || (c >= 0x2500 && c <= 0x257f); }

size_t schemeAt(std::u32string_view text) {
  for (const auto scheme : kSchemes) {
    if (text.size() > scheme.size() && std::equal(scheme.begin(), scheme.end(), text.begin(), [](char32_t a, char32_t b) { return a == (b >= 'A' && b <= 'Z' ? b + 32 : b); })) return scheme.size();
  }
  return 0;
}

// How many cells from the start can be part of an address.
size_t addressRun(std::u32string_view text) {
  size_t length = 0;
  for (; length < text.size(); ++length) {
    const char32_t c = text[length];
    // A wide character's second cell is empty.
    if (c == 0 && length > 0 && text[length - 1] >= 0x80) continue;
    if (c <= ' ' || c == 0x7f || among(c, U"<>\"`{}|\\^")) break;
    // Spaces, quotation marks, arrows and the lines of boxes.
    if (c >= 0x80 && (c <= 0xa0 || (c >= 0x2000 && c <= 0x2bff) || (c >= 0x3000 && c <= 0x303f))) break;
  }
  return length;
}

// The length without what only ends the sentence.
size_t withoutPunctuation(std::u32string_view address) {
  size_t length = address.size();
  for (; length > 0; --length) {
    const char32_t last = address[length - 1];
    const auto count = [&](char32_t c) { return std::count(address.begin(), address.begin() + std::ptrdiff_t(length), c); };
    if (last == ')' ? count('(') >= count(')') : last == ']' ? count('[') >= count(']') : !among(last, U".,;:!?'")) break;
  }
  return length;
}

// Whether a word at the start of a row reads like the rest of an address, and
// not like the next sentence or item.
bool readsOn(std::u32string_view address, std::u32string_view word) {
  if (among(address.back(), U"/=&?%#_-")) return true;
  if (std::all_of(word.begin(), word.end() - 1, digit) && among(word.back(), U".):")) return false;
  for (size_t i = 0; i < word.size(); ++i) {
    if (digit(word[i]) || among(word[i], U"/=&%#?_")) return true;
    if (among(word[i], U".-") && i > 0 && i + 1 < word.size() && letterOrDigit(word[i - 1]) && letterOrDigit(word[i + 1])) return true;
  }
  return false;
}

// The characters of a text, if each of them surely takes up one cell.
std::optional<std::u32string> narrow(std::string_view text) {
  std::u32string result;
  for (size_t i = 0; i < text.size();) {
    const auto byte = [&](size_t at) { return at < text.size() ? static_cast<unsigned char>(text[at]) : 0u; };
    const char32_t lead = byte(i);
    char32_t c = lead;
    if (lead < 0x80) i += 1;
    else if (lead < 0xe0) c = (lead & 0x1f) << 6 | (byte(i + 1) & 0x3f), i += 2;
    else if (lead < 0xf0) c = (lead & 0xf) << 12 | (byte(i + 1) & 0x3f) << 6 | (byte(i + 2) & 0x3f), i += 3;
    else return {};
    // Letters without accents of their own, punctuation, and lines and blocks.
    const bool sure = (c >= ' ' && c < 0x7f) || (c > 0xa0 && c < 0x300 && c != 0xad) || (c >= 0x2010 && c <= 0x2027) || (c >= 0x2500 && c <= 0x259f);
    if (!sure) return {};
    result += c;
  }
  return result;
}

void append(std::string& out, char32_t c) {
  if (c == 0) return;
  if (c < 0x80) out += char(c);
  else if (c < 0x800) out += {char(0xc0 | c >> 6), char(0x80 | (c & 0x3f))};
  else if (c < 0x10000) out += {char(0xe0 | c >> 12), char(0x80 | (c >> 6 & 0x3f)), char(0x80 | (c & 0x3f))};
  else out += {char(0xf0 | c >> 18), char(0x80 | (c >> 12 & 0x3f)), char(0x80 | (c >> 6 & 0x3f)), char(0x80 | (c & 0x3f))};
}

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
  endFind();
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

std::vector<Found> Terminal::find(std::string_view text, bool matchCase) {
  if (text.empty()) {
    endFind();
    return {};
  }
  if (!search_ && ghostty_search_new(nullptr, &search_, terminal_) != GHOSTTY_SUCCESS) return {};
  const GhosttyString needle{reinterpret_cast<const uint8_t*>(text.data()), text.size()};
  ghostty_search_set(search_, GHOSTTY_SEARCH_OPT_NEEDLE, &needle);
  ghostty_search_run(search_);
  GhosttySelectionBuffer buffer{};
  ghostty_search_get(search_, GHOSTTY_SEARCH_DATA_MATCHES, &buffer);
  std::vector<GhosttySelection> matches(buffer.len);
  buffer = {matches.data(), matches.size(), 0};
  if (ghostty_search_get(search_, GHOSTTY_SEARCH_DATA_MATCHES, &buffer) != GHOSTTY_SUCCESS) return {};
  std::vector<Found> result;
  for (auto match = matches.rbegin(); match != matches.rbegin() + ptrdiff_t(buffer.len); ++match) {
    Found found{};
    if (ghostty_terminal_point_from_grid_ref(terminal_, &match->start, GHOSTTY_POINT_TAG_SCREEN, &found.from) != GHOSTTY_SUCCESS) continue;
    if (ghostty_terminal_point_from_grid_ref(terminal_, &match->end, GHOSTTY_POINT_TAG_SCREEN, &found.to) != GHOSTTY_SUCCESS) continue;
    if (matchCase && this->text(*match) != text) continue;
    result.push_back(found);
  }
  return result;
}

void Terminal::endFind() {
  ghostty_search_free(std::exchange(search_, nullptr));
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

std::u32string Terminal::characters(uint32_t row, std::vector<Link>* marked) const {
  std::u32string result(size_t(lastColumn()) + 1, U' ');
  // Reading cell by cell is slow, and most text has a character for each.
  if (!rowFlag(row, GHOSTTY_ROW_DATA_HYPERLINK)) {
    if (const auto text = narrow(this->text({0, row}, {lastColumn(), row})); text && text->size() <= result.size()) {
      std::copy(text->begin(), text->end(), result.begin());
      return result;
    }
  }
  const auto scrolled = get<size_t>(GHOSTTY_TERMINAL_DATA_SCROLLBACK_ROWS);
  std::string address;
  for (uint16_t x = 0; x < result.size(); ++x) {
    // Finding a place in the history takes longer than one on the screen.
    GhosttyPoint point{};
    point.tag = row < scrolled ? GHOSTTY_POINT_TAG_SCREEN : GHOSTTY_POINT_TAG_ACTIVE;
    point.value.coordinate = {x, row < scrolled ? row : uint32_t(row - scrolled)};
    GhosttyGridRef ref{};
    GhosttyCell cell{};
    if (ghostty_terminal_grid_ref(terminal_, point, &ref) != GHOSTTY_SUCCESS) return result;
    ghostty_grid_ref_cell(&ref, &cell);
    uint32_t character = 0;
    ghostty_cell_get(cell, GHOSTTY_CELL_DATA_CODEPOINT, &character);
    result[x] = character;
    bool linked = false;
    ghostty_cell_get(cell, GHOSTTY_CELL_DATA_HAS_HYPERLINK, &linked);
    if (!linked) continue;
    // In use, but not part of an address in the text.
    result[x] = 1;
    if (!marked) continue;
    size_t length = 0;
    ghostty_grid_ref_hyperlink_uri(&ref, nullptr, 0, &length);
    address.resize(length);
    ghostty_grid_ref_hyperlink_uri(&ref, reinterpret_cast<uint8_t*>(address.data()), length, &length);
    if (!marked->empty() && marked->back().address == address) {
      auto& last = marked->back().parts.back();
      if (last.row == row && last.last + 1 == x) {
        last.last = x;
        continue;
      }
      if (last.row + 1 == row) {
        marked->back().parts.push_back({row, x, x});
        continue;
      }
    }
    marked->push_back({address, {{row, x, x}}, true});
  }
  return result;
}

std::vector<Link> Terminal::linksIn(uint32_t first, uint32_t last) const {
  std::vector<Link> result;
  std::u32string line;
  for (uint32_t row = first; row <= last; ++row) line += characters(row, &result);
  std::erase_if(result, [](const Link& link) {
    const auto& address = link.address;
    return !schemeAt(std::u32string(address.begin(), address.end())) || std::any_of(address.begin(), address.end(), [](unsigned char c) { return c < ' ' || c == 0x7f; });
  });
  for (auto& link : result) {
    std::string shown;
    for (const auto& part : link.parts) shown += text({part.first, part.row}, {part.last, part.row});
    link.named = shown != link.address;
  }

  const size_t columns = size_t(lastColumn()) + 1;
  const uint32_t rows = static_cast<uint32_t>(get<size_t>(GHOSTTY_TERMINAL_DATA_TOTAL_ROWS));
  for (size_t i = 0; i < line.size(); ++i) {
    if ((i > 0 && letterOrDigit(line[i - 1])) || !schemeAt(std::u32string_view(line).substr(i))) continue;
    std::u32string address;
    std::vector<GhosttyPointCoordinate> places;
    const auto add = [&](std::u32string_view text, uint16_t x, uint32_t row) {
      for (size_t at = 0; at < text.size(); ++at) places.push_back({uint16_t((x + at) % columns), uint32_t(row + (x + at) / columns)});
      address += text;
    };
    const auto rest = std::u32string_view(line).substr(i);
    add(rest.substr(0, addressRun(rest)), uint16_t(i % columns), uint32_t(first + i / columns));
    const size_t next = i + address.size();

    // A program that breaks lines itself leaves the rest of the address at the
    // start of the next row, within its own margins or borders.
    auto above = line.substr((places.back().y - first) * columns, columns);
    while (places.back().y >= last && places.back().y + 1 < rows && places.size() < kLinkRows * columns) {
      const size_t end = places.back().x;
      size_t left = std::min<size_t>(places.front().x, end), right = end + 1;
      while (left > 0 && !border(above[left - 1])) --left;
      while (right < columns && empty(above[right])) ++right;
      if ((right < columns && !border(above[right])) || right - end - 1 > kMargin) break;
      const uint32_t row = places.back().y + 1;
      if (firstRow(row) != row) break;
      const auto below = characters(row, nullptr);
      size_t from = left;
      while (from < right && empty(below[from])) ++from;
      if (from > places.front().x) break;
      const auto inside = std::u32string_view(below).substr(from, right - from);
      const auto word = inside.substr(0, addressRun(inside));
      if (word.empty() || schemeAt(word) || std::none_of(word.begin(), word.end(), letterOrDigit)) break;
      const bool full = from + word.size() - 1 == end;
      const bool alone = std::all_of(inside.begin() + std::ptrdiff_t(word.size()), inside.end(), empty);
      // A pane beside another is always broken like this, at its very edge.
      const bool pane = left > 0 || right < columns;
      if (!full && !readsOn(address, word) && !(right == end + 1 && (pane || alone))) break;
      // Had the lines been broken further right, others would reach further.
      const auto reachesFurther = [&](const std::u32string& cells) { return !std::all_of(cells.begin() + std::ptrdiff_t(end) + 1, cells.begin() + std::ptrdiff_t(right), empty); };
      if (reachesFurther(below)) break;
      add(word, uint16_t(from), row);
      above = below;
      if (!full) break;
    }

    const size_t length = withoutPunctuation(address);
    if (schemeAt(std::u32string_view(address).substr(0, length))) {
      Link link{{}, {}, false};
      for (size_t at = 0; at < length; ++at) {
        append(link.address, address[at]);
        if (link.parts.empty() || link.parts.back().row != places[at].y) link.parts.push_back({places[at].y, places[at].x, places[at].x});
        else link.parts.back().last = places[at].x;
      }
      result.push_back(std::move(link));
    }
    i = next - 1;
  }
  std::sort(result.begin(), result.end(), [](const Link& a, const Link& b) {
    return before({a.parts.front().first, a.parts.front().row}, {b.parts.front().first, b.parts.front().row});
  });
  return result;
}

static bool covers(const Link& link, GhosttyPointCoordinate at) {
  return std::any_of(link.parts.begin(), link.parts.end(), [&](const Link::Part& part) { return part.row == at.y && at.x >= part.first && at.x <= part.last; });
}

std::optional<Link> Terminal::linkAt(GhosttyPointCoordinate at) const {
  for (auto& link : links(at.y, at.y + 1)) {
    if (covers(link, at)) return std::move(link);
  }
  return {};
}

std::vector<Link> Terminal::links(uint32_t from, uint32_t to) const {
  // Reading cell by cell is slow, so first rule out what has no links.
  const auto worth = [this](uint32_t first, uint32_t last) {
    for (uint32_t row = first; row <= last; ++row) {
      if (rowFlag(row, GHOSTTY_ROW_DATA_HYPERLINK)) return true;
    }
    const auto text = this->text({0, first}, {lastColumn(), last});
    return text.find("://") != std::string::npos || text.find("ailto:") != std::string::npos || text.find("AILTO:") != std::string::npos;
  };
  std::vector<Link> result;
  if (from >= to) return result;
  // One that starts above can go on into these rows.
  const uint32_t start = from - std::min(from, kLinkRows);
  if (!worth(start, to - 1)) return result;
  for (uint32_t row = start; row < to;) {
    uint32_t last = row;
    while (last - row < 2 * kLinkRows && rowFlag(last, GHOSTTY_ROW_DATA_WRAP)) ++last;
    if (worth(row, last)) {
      for (auto& link : linksIn(row, last)) {
        const GhosttyPointCoordinate at{link.parts.front().first, link.parts.front().row};
        if (link.parts.front().row < to && !std::any_of(result.begin(), result.end(), [&](const Link& other) { return covers(other, at); })) result.push_back(std::move(link));
      }
    }
    row = last + 1;
  }
  std::erase_if(result, [&](const Link& link) { return link.parts.back().row < from; });
  return result;
}

std::vector<std::string> Terminal::addresses(size_t most) const {
  constexpr uint32_t kAtOnce = 256;
  std::vector<std::string> result;
  std::unordered_set<std::string> seen;
  for (uint32_t to = used(); to > 0 && result.size() < most;) {
    const uint32_t from = firstRow(to - std::min(to, kAtOnce));
    auto found = links(from, to);
    for (auto link = found.rbegin(); link != found.rend() && result.size() < most; ++link) {
      if (seen.insert(link->address).second) result.push_back(std::move(link->address));
    }
    to = from;
  }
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
