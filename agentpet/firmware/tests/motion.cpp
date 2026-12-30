#include "imu_gesture.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>

int main(){
  for(uint32_t base : {0U,0xffffff00U}){
    ShakeGesture g;
    uint32_t time=base;
    auto read=[&](float x,float y=-.14f,float z=-1.06f,uint32_t dt=40){
      time+=dt;return g.feed(time,x,y,z);
    };
    auto quiet=[&](int n){while(n--) assert(!read(-.07f));};
    auto gesture=[&](){assert(!read(.72f));assert(read(-.68f));};
    quiet(10);
    assert(!read(1.9f));quiet(14); // a single spike
    assert(!read(.79f));assert(!read(-.66f,-.14f,-1.06f,220)); // gap
    quiet(7);assert(!read(.83f));g.reset();assert(!read(-.76f));
    quiet(6);assert(!read(.41f));assert(read(-.45f));quiet(60);gesture();
    for(int i=0;i<12;i++)assert(!read(i%2?.9f:-.9f));
    quiet(34);gesture();quiet(56);
    assert(!read(.2f,.7f));assert(read(-.25f,-.84f));quiet(60);
    assert(!read(-.07f,-.14f,-1.8f));assert(read(-.07f,-.14f,-.28f));
    for(int i=0;i<8000;i++)assert(!read(-.07f+(i%5-2)*.015f));
    assert(!read(.7f));assert(!read(0,0,0));assert(!read(-.8f));
  }
  puts("PASS: static/noisy, single spike, invalid frame, stale sample, mode change, XYZ reversal, one action per shake and rollover");
}
