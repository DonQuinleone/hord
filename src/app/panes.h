#pragma once

#include <vector>

#include <QList>
#include <QRectF>

class Session;

// The terminals that share the window. Each but the first was split off an
// earlier one, which gives the whole layout.
class Panes {
 public:
  struct Pane {
    Session* session;
    Session* from = nullptr;
    bool below = false;
    // How much of the room the one it was split off keeps.
    double share = 0.5;
  };
  // The line between two of them, and the room it can move in.
  struct Divider {
    QRectF room;
    bool below;
    double share;
  };
  enum Side { Left, Right, Up, Down };

  explicit Panes(Session* first) : panes_{{first}} {}
  explicit Panes(std::vector<Pane> panes) : panes_(std::move(panes)) {}

  const std::vector<Pane>& all() const { return panes_; }
  int indexOf(const Session* session) const;
  // As parts of the window, which is 1 wide and 1 high.
  QList<QRectF> places() const;
  // One for each pane but the first.
  QList<Divider> dividers() const;

  void split(Session* from, Session* added, bool below);
  // Returns the one that takes over its room.
  Session* remove(const Session* session);
  void setShare(int divider, double share);
  // Moves the divider nearest to a pane so that it gets more room, or less.
  void grow(const Session* session, double by);
  // What is on one side of a pane, or null.
  Session* beside(const Session* session, Side side) const;

 private:
  std::vector<Pane> panes_;
};
