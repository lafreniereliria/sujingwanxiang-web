#pragma once
#include <stdint.h>
namespace MeterLights {
// Each column adds a distinct accent. The dominant frequency sets the palette.
inline uint32_t pixel(unsigned level, unsigned band, unsigned i) {
  static const uint32_t colors[][5]={
    {0xff330d,0xff5420,0xff7718,0xff9a20,0xffce42},
    {0x0bff78,0x0bff9e,0x11ffbe,0x2bffdf,0x45fcff},
    {0x216cff,0x5750ff,0x8644ff,0xb341ff,0xdd5eff}
  };
  return band<3 && i<level && i<5 ? colors[band][i] : 0;
}
}
