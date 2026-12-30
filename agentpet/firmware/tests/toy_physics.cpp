// Host test from firmware/: c++ -std=c++11 -O2 -Iinclude tests/toy_physics.cpp -o .pio/test_toy && .pio/test_toy
#include "toy_physics.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <initializer_list>

using ToyPhysics::Body;
using ToyPhysics::Discs;

static float square(float x) { return x*x; }
static float distance(const Body& a, const Body& b) {
  return sqrtf(square(a.x-b.x) + square(a.y-b.y));
}
template<int N> static float energy(const Body (&b)[N],float r) {
  float total = 0;
  for (const auto& a : b) total += .5f*(square(a.vx)+square(a.vy)+.5f*square(r*a.omega));
  return total;
}
struct Point { float x,y; };
template<int N> static Point center(const Body (&b)[N]) {
  Point c = {0,0};
  for (const auto& a : b) { c.x += a.x; c.y += a.y; }
  return {c.x/N,c.y/N};
}
template<int D,int N> static float penetration(const Body (&b)[N]) {
  using W = Discs<N,D>;
  float overlap = 0;
  for (int i=0; i<N; ++i) {
    const auto& a=b[i];
    assert(a.x>=W::left && a.x<=W::right && a.y>=W::top && a.y<=W::bottom);
    assert(std::isfinite(a.vx) && std::isfinite(a.vy) && std::isfinite(a.omega));
    assert(a.angle>=0 && a.angle<6.283186f);
    for (int j=i+1; j<N; ++j) overlap=fmaxf(overlap,D-distance(a,b[j]));
  }
  return overlap;
}

template<int D> static void contacts() {
  using W = Discs<2,D>;
  Body b[2] = {{100,100,120,0,0,0},{99+D,100,-120,0,0,0}};
  assert(W::pair(b[0],b[1]));
  assert(fabsf(b[0].vx+63.6f)<.01f && fabsf(b[0].vx+b[1].vx)<.01f);
  assert(b[0].omega==0.f && b[1].omega==0.f);
  assert(fabsf(distance(b[0],b[1])-D)<.001f);

  b[0]={100,100,100,90,0,0};
  b[1]={99+D,100,-100,0,0,0};
  const float before=energy(b,W::R);
  assert(W::pair(b[0],b[1]));
  assert(b[0].omega<0 && b[1].omega<0 && b[1].vy>0);
  assert(fabsf(b[0].vy+b[1].vy-90)<.001f && energy(b,W::R)<before);
  // A separating contact and an inward-moving piece behind a wall retain velocity.
  b[1].x-=1;
  const float vx=b[0].vx;
  assert(W::pair(b[0],b[1]) && b[0].vx==vx);
  b[0]={W::left-1,100,60,0,0,0};
  assert(W::walls(b[0]) && b[0].vx==60 && b[0].x==W::left);

  for (float sign : {-1.f,1.f}) {
    Body a={150,W::bottom+1,120*sign,160,0,0};
    W::walls(a);
    assert(a.omega*sign>0 && fabsf(a.vx-W::R*a.omega)<.001f);
    assert(fabsf(a.vy+73.6f)<.001f);
    a={W::right+1,150,160,120*sign,0,0};
    W::walls(a);
    assert(a.omega*sign<0 && fabsf(a.vy+W::R*a.omega)<.001f);
  }
  Body slow={140,W::bottom+.1f,0,8,0,0};
  W::walls(slow);
  assert(slow.vy==0);
  b[0]=b[1]={120,120,0,0,0,0};
  W::step(b,0,0);
  assert(penetration<D>(b)<.001f);
  b[0]={120,120,20000,0,0,0};
  b[1]={178,120,-20000,0,0,0};
  for (int i=0;i<12;++i) {
    W::step(b,0,0);
    assert(b[0].x<b[1].x && penetration<D>(b)<.001f);
  }
  assert(b[0].vx<0 && b[1].vx>0);
}

// Six discs standing exactly on top of each other, in both array orders.
template<int D> static float stack() {
  using W = Discs<6,D>;
  float worst=0;
  for (int reverse=0;reverse<=1;++reverse) {
    Body a[6]={};
    for (int i=0;i<6;i++) { a[i].x=146; a[i].y=W::bottom-(reverse?5-i:i)*D; }
    for (int i=0;i<1000;i++) {
      W::step(a,0,1);
      worst=fmaxf(worst,penetration<D>(a));
    }
  }
  return worst;
}

template<int N,int D> static void exercise() {
  using W=Discs<N,D>;
  std::printf("%d x %d  pairs=%d pixels=%d",N,D,N*(N-1)/2,N*D*D);
  contacts<D>();
  const float stacked=stack<D>();
  std::printf(" stack=%.3f",stacked);
  assert(stacked<.50f);
  Body b[N];
  W::reset(b);
  assert(b[0].y<100 && penetration<D>(b)==0);
  const Point start=center(b);
  for (int i=0;i<169;++i) {
    const float e=energy(b,W::R);
    W::step(b,0,0);
    assert(energy(b,W::R)<=e+.002f);
  }
  const Point rest=center(b);
  std::printf(" flat=(%.1f,%.1f) energy=%.3f",rest.x-start.x,rest.y-start.y,energy(b,W::R));
  assert(fabsf(rest.x-start.x)<25 && fabsf(rest.y-start.y)<60);
  assert(energy(b,W::R)==0);
  W::drop(b,0,146,256);
  assert(b[0].y-W::R>180 && b[0].vy<0 && b[1].y-W::R<180);
  assert(penetration<D>(b)<.001f);
  // An occupied tap chooses the near edge of the blocked area, not a far cell.
  W::reset(b);
  const float tapX=b[0].x+1, tapY=b[0].y;
  W::drop(b,1,tapX,tapY);
  assert(b[1].x>b[0].x && fabsf(distance(b[1],b[0])-D)<.2f && penetration<D>(b)<.001f);
  for (const auto& p : {Point{146,160},Point{0,400},Point{345,0}}) {
    for (int i=0;i<3*N;i++) {
      W::drop(b,i%N,p.x,p.y);
      assert(penetration<D>(b)<.001f);
    }
  }
  W::reset(b);
  for (const auto& g : {Point{-.515625f,0},Point{.515625f,0},Point{0,.3125f},Point{0,-.3125f}}) {
    for (int i=0;i<263;++i) W::step(b,g.x,g.y);
    const auto p=center(b);
    std::printf(" %s=%.0f",g.x<0?"L":g.x>0?"R":g.y<0?"U":"D",g.x?p.x:p.y);
    assert((p.x-146)*g.x+(p.y-151)*g.y>15.f);
  }
  // Sustained diagonal pressure into a corner must not spin resting discs.
  Body corner[N];
  W::reset(corner);
  for (int i=0;i<1250;i++) W::step(corner,.707f,.707f);
  const Point loaded=center(corner);
  for (int i=0;i<250;i++) {
    W::step(corner,.707f,.707f);
    for (const auto& a : corner) assert(a.omega==0.f);
  }
  assert(fabsf(center(corner).x-loaded.x)<.5f && fabsf(center(corner).y-loaded.y)<.5f);
  // Rotate gravity, reverse it suddenly and inject crowded corner taps.
  float worst=0;
  for (int i=0;i<12500;i++) {
    const float phase=.028f*i+(i/387%2)*3.14159265f;
    if (i%97==0) W::drop(b,(i/97)%N,i%2?2:290,i%3?301:2);
    W::step(b,cosf(phase),sinf(phase));
    worst=fmaxf(worst,penetration<D>(b));
  }
  // Level the table after the stress run. A pile on a tipped table can
  // still roll sideways, especially when perched above a tiny gap.
  for (int i=0;i<300;i++) W::step(b,0,0);
  assert(energy(b,W::R)==0.f);
  const auto base=center(b);
  for (int i=0;i<250;i++) W::step(b,0,0);
  const auto end=center(b);
  std::printf(" peak=%.3f settled=%.4f drift=(%.3f,%.3f)\n",
              worst,penetration<D>(b),end.x-base.x,end.y-base.y);
  assert(worst<1.5f && penetration<D>(b)<.5f);
  assert(fabsf(end.x-base.x)<.5f && fabsf(end.y-base.y)<.5f);
}
int main(){
  setbuf(stdout,nullptr);
  exercise<9,40>();
  exercise<12,34>();
  exercise<7,44>();
  puts("PASS: rolling, impacts, edges, stacks, flat rest, placement, tilt and stress");
}
