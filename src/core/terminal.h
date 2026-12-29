#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <ghostty/vt.h>

namespace hord {

// One point of a command, in the order the points appear on screen. The shell
// reports all of them for a command it marks. Otherwise there is only the
// point where typing began.
struct SavedMark {
  enum Kind : uint32_t { Typed, Nested, Prompt, ShellTyped, Output, End, FilledEnd };
  uint32_t row;
  uint16_t column;
  Kind kind = Typed;
  std::optional<int32_t> status = {};
};

struct Command {
  // The first row of the prompt.
  uint32_t row;
  // Where typing began, and the last row the command line covers.
  GhosttyPointCoordinate typed;
  uint32_t lastRow;
  // One past the last row of the output.
  uint32_t endRow;
  std::string text;
  // Known only when the shell reports it.
  std::optional<int32_t> status;
};

struct Link {
  // What it covers of one row, the last column included.
  struct Part {
    uint32_t row;
    uint16_t first, last;
  };
  std::string address;
  std::vector<Part> parts;
  // Whether the text is something other than the address.
  bool named;
};

// Where some text was found, both ends included.
struct Found {
  GhosttyPointCoordinate from, to;
};

// From one row up to another.
struct Rows {
  uint32_t from, to;
};

struct Colours {
  GhosttyColorRgb background{}, foreground{}, cursor{};
  std::array<GhosttyColorRgb, 16> palette{};
  bool dark = true;
};

// A terminal that remembers where each command was entered. A shell can report
// where its prompts, commands and output begin (OSC 133), which is exact. For
// any other shell, such as one on a remote host, the bookmarks come from the
// user's own key presses and from comparing prompts.
class Terminal {
 public:
  Terminal(uint16_t columns, uint16_t rows);
  Terminal(std::span<const uint8_t> snapshot, std::span<const SavedMark> marks);
  ~Terminal();
  Terminal(const Terminal&) = delete;
  Terminal& operator=(const Terminal&) = delete;

  void write(std::span<const uint8_t> output);
  void resize(uint16_t columns, uint16_t rows, uint32_t cellWidth, uint32_t cellHeight);

  void setColours(const Colours& colours);
  // Applies until a program asks for a shape of its own.
  void setCursorShape(GhosttyCursorStyle shape);

  // Readies what an ended program left behind for a new one to carry on below.
  void settle();

  // Call with bytes the user typed or pasted, before they are sent.
  void noteInput(std::string_view input);

  std::vector<Command> commands(size_t first = 0, size_t count = SIZE_MAX) const;
  size_t commandCount() const { return places().size(); }
  // What the shell reports of the last command it marked.
  bool running() const { return running_; }
  std::optional<int32_t> lastStatus() const;
  // Whether the last command has yet to return to its prompt.
  bool busy() const;
  std::string output(size_t command, bool includeCommand = false) const;
  // Every row in use, as the prompt and then each command with its output,
  // from the newest to the oldest. The last ones are taken together once the
  // others have enough rows.
  std::vector<Rows> newestFirst(uint32_t enough = UINT32_MAX) const;

  std::string selectedText() const;

  // Everywhere the text is on the screen and in the history, oldest first.
  // Without case, only ASCII letters match the other case.
  std::vector<Found> find(std::string_view text, bool matchCase);
  void endFind();

  // Links that programs marked (OSC 8), and addresses in the text. Only those
  // that open in a browser or a mail program, so that nothing a program prints
  // can make a click open a file or an app.
  std::vector<Link> links(uint32_t from, uint32_t to) const;
  std::optional<Link> linkAt(GhosttyPointCoordinate at) const;
  // The addresses of the newest links, each of them once.
  std::vector<std::string> addresses(size_t most) const;

  std::vector<uint8_t> snapshot() const;
  std::vector<SavedMark> savedMarks() const;

  GhosttyTerminal handle() const { return terminal_; }

  struct TrackedDeleter {
    void operator()(GhosttyTrackedGridRef ref) const { ghostty_tracked_grid_ref_free(ref); }
  };
  // A place that moves with the text it is in.
  using Tracked = std::unique_ptr<std::remove_pointer_t<GhosttyTrackedGridRef>, TrackedDeleter>;
  Tracked track(GhosttyPointTag tag, uint16_t x, uint32_t y) const;
  std::optional<GhosttyPointCoordinate> position(const Tracked& mark) const;

  // The first row in the window of a view with the newest at the top, once it
  // was scrolled.
  Tracked held;

  // For the terminal's callbacks, whose user data is the Terminal itself.
  void* owner = nullptr;

 private:
  struct Entry {
    // Nested means typed while a command that the shell marked was running,
    // for example in an SSH session.
    enum Kind { Shell, Keys, Nested } kind = Keys;
    Tracked prompt, typed, output, end;
    // The line up to where typing started. Once it reads otherwise, the command
    // has been erased and something else is in its place.
    std::string before;
    // The end's own cell is the last of the output, not the first after it.
    bool filled = false;
    std::optional<int32_t> status;
  };
  // Where an entry is now.
  struct Place {
    const Entry* entry;
    GhosttyPointCoordinate typed;
    uint32_t row, lastRow;
    GhosttyPointCoordinate output;
  };

  Tracked trackCursor() const;
  std::string text(GhosttyPointCoordinate from, GhosttyPointCoordinate to) const;
  std::string text(const GhosttySelection& selection) const;
  std::string typedText(const Place& place) const;
  std::string lineBefore(GhosttyPointCoordinate at) const;
  GhosttyCell cell(GhosttyPointCoordinate at, GhosttyStyle* style = nullptr) const;
  bool isInput(GhosttyPointCoordinate at) const;
  bool rowFlag(uint32_t row, GhosttyRowData flag) const;
  // The characters of a row, one for each cell. Adds the links marked in it.
  std::u32string characters(uint32_t row, std::vector<Link>* marked) const;
  std::vector<Link> linksIn(uint32_t first, uint32_t last) const;
  uint32_t firstRow(uint32_t row) const;
  uint32_t lastRow(uint32_t row) const;
  uint16_t lastColumn() const { return get<uint16_t>(GHOSTTY_TERMINAL_DATA_COLS) - 1; }
  GhosttyPointCoordinate cursor() const;
  bool echoed(GhosttyPointCoordinate at) const;
  bool shows(const Entry& entry, GhosttyPointCoordinate at) const;
  bool erased(const Entry& entry, GhosttyPointCoordinate at) const { return lineBefore(at) != entry.before; }
  void forgetErased();
  bool atPromptLike(GhosttyPointCoordinate typed) const;
  uint32_t rowsAbove(const std::vector<Place>& places) const;
  std::vector<Place> places(uint32_t enough = UINT32_MAX) const;
  // One past the last row that is not blank or has the cursor.
  uint32_t used() const;
  // The newest entry that is a command, even if it has been erased.
  const Entry* newest() const;
  // Just past the output.
  GhosttyPointCoordinate end(const std::vector<Place>& places, size_t command) const;
  void configure();
  void submit();
  bool typedElsewhere() const;
  void shellReported(const GhosttyTerminalSemanticPrompt& event);
  void endCommand(std::optional<int32_t> status);

  template <typename T>
  T get(GhosttyTerminalData key) const {
    T value{};
    ghostty_terminal_get(terminal_, key, &value);
    return value;
  }

  GhosttyTerminal terminal_ = nullptr;
  // Kept between finds, so that only what changed is looked through again.
  GhosttySearch search_ = nullptr;
  std::vector<Entry> entries_;
  Tracked typing_;
  // What the shell has reported about the prompt on screen.
  Entry next_;
  bool secondary_ = false;
  // Whether a command that the shell marked is running.
  bool running_ = false;
  bool marked_ = false;
  uint16_t typingColumn_ = 0;
  bool pasting_ = false;
};

}  // namespace hord
