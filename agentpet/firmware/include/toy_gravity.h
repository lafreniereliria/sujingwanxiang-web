#pragma once
#include <cmath>
#include <stdint.h>

// Portrait screen coordinates: right and down are positive. Offsets measured
// with this unit lying screen-up, in g (one high-byte count is 1/64 g).
// Never zero on page entry: the user may already be holding the board tilted.
namespace Gravity {
struct Vec { float x,y; };
constexpr float flatX=-4.f/64.f, flatY=-4.f/64.f;
inline Vec fromSensor(float x,float y){
  return {y-flatY, -(x-flatX)};
}
inline float easedAxis(float value){
  // Three high-byte counts off the calibrated zero can persist after
  // setting the unit down. Fade in smoothly, preserving full gain at .08 g.
  constexpr float rest=.052f, full=.080f;
  const float v=fabsf(value);
  if(v<=rest) return 0;
  if(v>=full) return value;
  const float u=(v-rest)/(full-rest);
  return value*u*u*(3.f-2.f*u);
}
inline Vec screenForce(float x,float y){
  Vec g{easedAxis(x),easedAxis(y)};
  const float n=g.x*g.x+g.y*g.y;
  if(n>1.f){
    const float k=1.f/sqrtf(n);
    g.x*=k; g.y*=k;
  }
  return g;
}
inline float blend(uint32_t dt){
  // Time-based smoothing so a long LCD transfer does not add extra lag.
  return 1.f-expf(-float(dt)/36.f);
}
} // namespace Gravity
