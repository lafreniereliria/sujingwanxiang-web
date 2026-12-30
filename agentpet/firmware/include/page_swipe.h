#pragma once

// Screen pixels. Measure the contact from down to lift, not the velocity of
// repeated samples during release debounce. A deliberate drag back cancels.
namespace PageSwipe {
constexpr int distance=48;
inline bool horizontal(int dx,int dy,int limit=distance) {
  const int x=dx<0 ? -dx : dx;
  return x>=limit && x>dy && x>-dy;
}
}
