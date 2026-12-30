#pragma once
#include <stdint.h>

namespace AudioLevel {
// UI, saved preferences and Bridge reports use the same percentage.
constexpr uint8_t low = 0;
constexpr uint8_t high = 100;
constexpr uint8_t normal = 77;      // previous 100, including the default
constexpr uint8_t noticeMax = 32;   // previous 42, no louder alerts

inline uint8_t normalize(uint8_t value) {
  return value <= high ? value : normal;
}

// A separate preference key is essential: e.g. legacy 83 and current 83
// represent different gains. Never rescale an already-migrated percentage.
inline uint8_t fromLegacy(uint8_t value) {
  if (value > 130) return normal;
  if (value && value < 30) value=30;
  return uint8_t((unsigned(value)*10+6)/13);
}

// Reuse the calibrated gain curve at the nearest old drive step. The
// extended quiet end is continuous down to silence (no 30% clamp).
inline float gain(uint8_t level) {
  const unsigned drive=(unsigned(normalize(level))*13+5)/10;
  const float x=drive/100.0f;
  return 0.70794578f * (x <= 1.0f ? x * x : x);
}
}
