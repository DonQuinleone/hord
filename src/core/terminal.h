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

struct SavedMark {
  uint32_t row;
  uint16_t column;
};

struct Command {
  uint32_t row;
  // Where typing began, and the last row the command line covers.
  GhosttyPointCoordinate typed;
  uint32_t lastRow;
  std::string text;
};

struct Colours {
  GhosttyColorRgb background{}, foreground{}, cursor{};
  std::array<GhosttyColorRgb, 16> palette{};
  bool dark = true;
};

// A terminal that remembers where each command was entered. The bookmarks come
// from the user's own key presses, so they work on any remote host without
// shell integration being installed there.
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

  // Call with bytes the user typed or pasted, before they are sent.
  void noteInput(std::string_view input);

  std::vector<Command> commands() const;
  size_t commandCount() const { return entered().size(); }
  // One past the last row of a command's output.
  uint32_t endRow(size_t command) const;
  // Whether the last command has yet to return to its prompt.
  bool busy() const;
  std::string output(size_t command, bool includeCommand = false) const;

  std::string selectedText() const;

  std::vector<uint8_t> snapshot() const;
  std::vector<SavedMark> savedMarks() const;

  GhosttyTerminal handle() const { return terminal_; }

 private:
  struct TrackedDeleter {
    void operator()(GhosttyTrackedGridRef ref) const { ghostty_tracked_grid_ref_free(ref); }
  };
  using Tracked = std::unique_ptr<std::remove_pointer_t<GhosttyTrackedGridRef>, TrackedDeleter>;

  // The cell where typing began, just after the prompt.
  Tracked track(GhosttyPointTag tag, uint16_t x, uint32_t y) const;
  std::optional<GhosttyPointCoordinate> position(const Tracked& mark) const;
  std::string text(GhosttyPointCoordinate from, GhosttyPointCoordinate to) const;
  std::string text(const GhosttySelection& selection) const;
  std::string lineBefore(GhosttyPointCoordinate at) const;
  bool rowFlag(uint32_t row, GhosttyRowData flag) const;
  uint32_t firstRow(uint32_t row) const;
  uint32_t lastRow(uint32_t row) const;
  GhosttyPointCoordinate cursor() const;
  std::vector<GhosttyPointCoordinate> entered() const;
  bool echoed(GhosttyPointCoordinate at) const;
  uint32_t endRow(const std::vector<GhosttyPointCoordinate>& marks, size_t command) const;
  void configure();
  void submit();
  bool typedElsewhere() const;

  template <typename T>
  T get(GhosttyTerminalData key) const {
    T value{};
    ghostty_terminal_get(terminal_, key, &value);
    return value;
  }

  GhosttyTerminal terminal_ = nullptr;
  std::vector<Tracked> marks_;
  Tracked typing_;
  uint16_t typingColumn_ = 0;
  bool pasting_ = false;
};

}  // namespace hord
