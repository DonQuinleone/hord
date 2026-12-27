#include "app/panes.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kLeast = 0.1;
constexpr double kSame = 1e-6;

}  // namespace

int Panes::indexOf(const Session* session) const {
  const auto found = std::find_if(panes_.begin(), panes_.end(), [&](const Pane& pane) { return pane.session == session; });
  return found == panes_.end() ? -1 : int(found - panes_.begin());
}

QList<QRectF> Panes::places() const {
  QList<QRectF> result = {{0, 0, 1, 1}};
  const auto rooms = dividers();
  for (size_t i = 1; i < panes_.size(); ++i) {
    const auto& [room, below, share] = rooms[qsizetype(i) - 1];
    const double width = room.width() * share, height = room.height() * share;
    result[indexOf(panes_[i].from)] = below ? QRectF(room.x(), room.y(), room.width(), height) : QRectF(room.x(), room.y(), width, room.height());
    result.append(below ? room.adjusted(0, height, 0, 0) : room.adjusted(width, 0, 0, 0));
  }
  return result;
}

QList<Panes::Divider> Panes::dividers() const {
  QList<Divider> result;
  std::vector<QRectF> rooms = {{0, 0, 1, 1}};
  for (size_t i = 1; i < panes_.size(); ++i) {
    const auto& pane = panes_[i];
    auto& from = rooms[size_t(indexOf(pane.from))];
    const auto room = from;
    result.append({room, pane.below, pane.share});
    if (pane.below) from.setHeight(room.height() * pane.share);
    else from.setWidth(room.width() * pane.share);
    rooms.push_back(pane.below ? room.adjusted(0, from.height(), 0, 0) : room.adjusted(from.width(), 0, 0, 0));
  }
  return result;
}

void Panes::split(Session* from, Session* added, bool below) { panes_.push_back({added, from, below}); }

Session* Panes::remove(const Session* session) {
  const auto at = std::find_if(panes_.begin(), panes_.end(), [&](const Pane& pane) { return pane.session == session; });
  if (at == panes_.end()) return nullptr;
  const auto last = std::find_if(panes_.rbegin(), panes_.rend(), [&](const Pane& pane) { return pane.from == session; });
  if (last == panes_.rend()) {
    auto* from = at->from;
    panes_.erase(at);
    return from;
  }
  // What was split off it last lies beside all that it still has.
  auto* heir = last->session;
  panes_.erase(std::next(last).base());
  at->session = heir;
  for (auto& pane : panes_) {
    if (pane.from == session) pane.from = heir;
  }
  return heir;
}

void Panes::setShare(int divider, double share) {
  if (divider >= 0 && size_t(divider) + 1 < panes_.size()) panes_[size_t(divider) + 1].share = std::clamp(share, kLeast, 1 - kLeast);
}

void Panes::grow(const Session* session, double by) {
  // The last cut that shaped it is next to it.
  for (size_t i = panes_.size(); i-- > 1;) {
    const auto& pane = panes_[i];
    if (pane.session == session) return setShare(int(i) - 1, pane.share - by);
    if (pane.from == session) return setShare(int(i) - 1, pane.share + by);
  }
}

Session* Panes::beside(const Session* session, Side side) const {
  const int index = indexOf(session);
  if (index < 0) return nullptr;
  const auto all = places();
  const auto here = all[index];
  Session* best = nullptr;
  double nearest = 2;
  for (int i = 0; i < all.size(); ++i) {
    const auto& there = all[i];
    const bool touches = side == Left    ? std::abs(there.right() - here.left()) < kSame
                         : side == Right ? std::abs(there.left() - here.right()) < kSame
                         : side == Up    ? std::abs(there.bottom() - here.top()) < kSame
                                         : std::abs(there.top() - here.bottom()) < kSame;
    if (i == index || !touches) continue;
    // Of several, the one level with the middle.
    const bool across = side == Left || side == Right;
    const double middle = across ? here.center().y() : here.center().x();
    const double from = across ? there.top() : there.left(), to = across ? there.bottom() : there.right();
    const double away = middle < from ? from - middle : middle > to ? middle - to : 0;
    const bool meets = across ? there.top() < here.bottom() - kSame && here.top() < there.bottom() - kSame : there.left() < here.right() - kSame && here.left() < there.right() - kSame;
    if (meets && away < nearest) {
      nearest = away;
      best = panes_[size_t(i)].session;
    }
  }
  return best;
}
