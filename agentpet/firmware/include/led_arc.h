#pragma once
#include <stdint.h>
#include "board_pins_35b.h"

// S3 RMT0, 40 MHz. Encode a complete GRB frame, including a zero-duration
// terminator. At 33 ms between submissions the line is idle for >32 ms.
// This keeps the former 250/625/375 ns WS2812 timing and 180/255 brightness.
namespace LedArc {
constexpr unsigned words = NUM_LEDS * 24 + 1;
constexpr uint32_t pulse(unsigned high) {
  return (50U-high)<<16 | 0x8000U | high;
}
// Keep aggregate drive at or below the previous four-pixel 25% white frame.
// Limit only high simultaneous demand; ordinary saturated colours are untouched.
template<typename RGB>
void budget(RGB (&leds)[NUM_LEDS]){
  constexpr unsigned maxSum=4u*3u*91u;
  unsigned sum=0;
  for(auto& c:leds) sum+=unsigned(c.r)+c.g+c.b;
  if(sum>maxSum) for(auto& c:leds){
    c.r=unsigned(c.r)*maxSum/sum;
    c.g=unsigned(c.g)*maxSum/sum;
    c.b=unsigned(c.b)*maxSum/sum;
  }
}
template<typename Item,typename RGB>
void encode(Item (&frame)[words], const RGB (&leds)[NUM_LEDS]){
  unsigned n=0;
  for(const auto& c:leds){
    const uint8_t grb[3]={c.g,c.r,c.b};
    for(uint8_t component:grb){
      const uint8_t scaled=(unsigned(component)*181U)>>8;
      for(uint8_t bit=0x80;bit;bit>>=1)
        frame[n++].val=(scaled&bit)?pulse(35):pulse(10);
    }
  }
  frame[n].val=0;
}
}
