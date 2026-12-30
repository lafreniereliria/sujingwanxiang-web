#include <cassert>
#include <cstdio>
#include "led_arc.h"
struct Color {uint8_t r,g,b;};
struct Item {uint32_t val;};
int main(){
  Item data[LedArc::words];
  Color colors[NUM_LEDS]={};
  static_assert(NUM_LEDS==5 && LedArc::words==121 && LedArc::words<=144,"must fit three S3 TX blocks");
  for(unsigned k=0;k<256;k++){
    for(unsigned j=0;j<NUM_LEDS;j++)
      colors[j]={uint8_t(k+j),uint8_t(255-k-j),uint8_t(k*13+j)};
    LedArc::encode(data,colors);
    unsigned n=0;
    for(const Color& c:colors){
      uint8_t output[3]={};
      for(auto& component: output)for(int bit=0;bit<8;bit++){
        const uint32_t pulse=data[n++].val;
        const unsigned high=pulse&0x7fff,low=(pulse>>16)&0x7fff;
        assert((pulse&0x80008000U)==0x8000U && high+low==50);
        assert(high==35 || high==10);
        component=component*2+(high==35);
      }
      assert(output[0]==c.g*181/256 && output[1]==c.r*181/256 && output[2]==c.b*181/256);
    }
    assert(n+1==LedArc::words && data[n].val==0);
  }
  for(auto& c:colors)c={91,91,91};
  LedArc::budget(colors);
  for(auto& c:colors)assert(c.r==72 && c.g==72 && c.b==72);
  for(auto& c:colors)c={0,91,80};
  LedArc::budget(colors);
  for(auto& c:colors)assert(c.r==0 && c.g==91 && c.b==80);
  puts("PASS: 5 LEDs, 256 intensities, GRB order, 800 kHz pulse widths, brightness and terminator");
}
