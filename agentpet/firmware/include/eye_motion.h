#pragma once
#include <stdint.h>
#include <math.h>

// Subpixel coordinates, in 1/64 of a pixel. Compute a pose from the clock,
// never from the count of frames the LCD happened to finish.
namespace EyeMotion {
constexpr int unit = 64;
inline float wave(uint32_t ms, uint32_t period) {
  return sinf(float(ms % period) * (6.28318530718f / period));
}
inline int nearest(float x) {return int(x + (x < 0 ? -0.5f : 0.5f));}
inline float ease(float t) {return t*t*(3.0f-2.0f*t);}
inline float closure(uint32_t ms) {
  // Slightly different intervals. A short close, soft contact, slower lift.
  unsigned t=ms % 11800;
  if(t>=10000) t-=10000;
  else if(t>=5420) t-=5420;
  else if(t>=2520) t-=2520;
  else return 0;
  if(t<95) return ease(t/95.f);
  if(t<112) return 1;
  if(t<264) return 1-ease((t-112)/152.f);
  return 0;
}
struct Pose {
  int bob, offset, x, y;
  float shut;
};
inline Pose pose(uint32_t ms, bool coding, bool sleeping) {
  const float breath = wave(ms, sleeping ? 4200 : 3200) * (sleeping ? 3.0f : 3.4f);
  const int bob = nearest(breath);
  // Keep the eyes in sync, with a wider horizontal gaze when reading code.
  const float x = coding ? 4.45f*wave(ms,2290)+0.78f*wave(ms,890)
                         : 2.75f*wave(ms,4050)+0.85f*wave(ms,1730);
  const float y = 1.35f*wave(ms+515,2840) + 0.48f*wave(ms,1390);
  return {bob,nearest((breath-bob)*unit),nearest(x*unit),nearest(y*unit),closure(ms)};
}
}
