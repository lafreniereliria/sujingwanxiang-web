#include "ui_manager.h"
#include "ui_widgets.h"
#include "toy_gravity.h"
#include "generated/toy_icons.inc"
#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace Widgets;
static_assert(toyPixels==ToyPhysics::size,"Rebuild the toy graphics at the collision diameter");
static constexpr float tau=6.28318530718f;
static constexpr int radius=toyPixels/2;

void PetUiManager::buildPage7Toy(lv_obj_t* p) {
  heading(p, "重力解压玩具", "右滑返回 · 左滑首页");
  const char* themes[] = {"$1 金币雨", "奶油糖果", "星星萌球"};
  for (int i = 0; i < 3; ++i) {
    auto* tab = toy_.tabs[i] = box(p, 14 + 100 * i, 38, 92, 36, 10);
    caption(tab, themes[i], 0, 0, &smallFont, LV_ALIGN_CENTER);
  }
  auto* stage = toy_.stage = surface(p, 14, 82, 292, 338, 18);
  // One recognizer owns the last tile, including swipes starting on a theme tab.
  // Do not let tileview also advance on release (left wraps beyond its last tile).
  lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
  for (auto* obj : {p, stage, toy_.tabs[0], toy_.tabs[1], toy_.tabs[2]}) {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_PRESS_LOCK);
    for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_LONG_PRESSED, LV_EVENT_RELEASED})
      lv_obj_add_event_cb(obj, onToy, code, this);
  }
  toy_.readout = secondary(stage, "触控", 11, 311);
  secondary(stage, "轻点掉落 · 长按拖动", -11, 311, LV_ALIGN_TOP_RIGHT);
  for (auto& d : toy_.discs) d.sprite = lv_image_create(stage);
  selectToy(0);
}

void PetUiManager::selectToy(int theme) {
  toy_.theme = theme;
  toy_.next = 0;
  toy_.tilting = false;
  toy_.drag_until = 0;
  for (int i = 0; i < 3; ++i) {
    updateBackground(toy_.tabs[i], i == theme ? 0xC77416 : dark_ ? 0x1A202B : 0xEFE7DA);
    textColor(toy_.tabs[i], i == theme || dark_ ? 0xFFFFFF : 0x2E2620);
  }
  ToyPhysics::reset(toy_.bodies);
  toy_.remainder=0;
  toy_.last=lv_tick_get();
  toy_.lastAngle=1000;
  for (int i=0; i<kBodies; ++i) {
    const auto& b=toy_.bodies[i];
    auto& d=toy_.discs[i];
    d.roll=0;
    d.x=lroundf(b.x); d.y=lroundf(b.y); d.phase=0;
    lv_image_set_src(d.sprite,&toy_icons[theme*3+(i+i/3)%3][0]);
    lv_obj_set_pos(d.sprite,d.x-radius,d.y-radius);
  }
}

void PetUiManager::onToy(lv_event_t* e) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto& toy = ui.toy_;
  auto* obj = lv_event_get_current_target(e);
  const auto code = lv_event_get_code(e);
  lv_point_t pt;
  lv_indev_get_point(lv_indev_active(), &pt);
  if (code == LV_EVENT_PRESSED) {
    toy.press = pt;
    toy.moved = toy.tilting = false;
    return;
  }
  const int dx = pt.x - toy.press.x, dy = pt.y - toy.press.y;
  if (std::abs(dx) > 12 || std::abs(dy) > 12) toy.moved = true;
  if (code == LV_EVENT_LONG_PRESSED && obj == toy.stage && !toy.moved) toy.tilting = true;
  if (toy.tilting) {
    if (code == LV_EVENT_RELEASED) {
      toy.tilting = false;
      toy.drag_until = 0;
      return;
    }
    toy.drag = fminf(1, fmaxf(-1, (pt.x - 160) / 120.0f));
    toy.drag_until = lv_tick_get() + 180;
    return;
  }
  if (code != LV_EVENT_RELEASED || ui.currentPage() != kToy || ui.scrolling()) return;
  if (toy.moved) {
    ui.finishSwipe(dx,dy);
    return;
  }
  for (int i = 0; i < 3; ++i) {
    if (obj == toy.tabs[i]) {
      ui.selectToy(i);
      return;
    }
  }
  if (obj != toy.stage) return;
  lv_area_t rect;
  lv_obj_get_coords(toy.stage, &rect);
  const int idx=toy.next;
  toy.next=(idx+1)%kBodies;
  ToyPhysics::drop(toy.bodies,idx,pt.x-rect.x1,pt.y-rect.y1);
  toy.discs[idx].roll=0.f;
  ++toy.view.drops;
}

void PetUiManager::setTilt(float x, float y, bool valid) {
  auto& t=toy_;
  const uint32_t now=lv_tick_get();
  const uint32_t dt=now-t.tilt_at;
  const float alpha=(!t.imu || !valid || dt>130) ? 1.f : Gravity::blend(dt);
  t.tilt_x+=((valid?x:0.f)-t.tilt_x)*alpha;
  t.tilt_y+=((valid?y:0.f)-t.tilt_y)*alpha;
  t.tilt_at=now;
  t.imu=valid;
}

void PetUiManager::animateToy(uint32_t now) {
  auto& t = toy_;
  const uint32_t delta = now - t.last;
  if (delta < 8U) return;
  t.last = now;
  if(delta>200U) t.tilting=false;
  const bool drag = t.tilting && int32_t(t.drag_until-now)>0;
  const auto force = Gravity::screenForce(t.tilt_x,t.tilt_y);
  const float gx = drag ? t.drag : t.imu ? force.x : 0.f;
  // Do not kick the pieces downward during the IMU warm-up on page entry.
  const float fallback = now-t.entered<220U ? 0.f : 1.f;
  const float gy = drag ? 1.f : t.imu ? force.y : fallback;
  const bool level = gx==0.f && gy==0.f;
  // 125 Hz dynamics. Carry fractions across display transfers; never
  // integrate the time spent away from this page as one giant fall.
  unsigned debt=t.remainder+(delta>96U?96U:delta);
  while(debt>=8){
    ToyPhysics::step(t.bodies,gx,gy);
    for(int i=0;i<kBodies;i++){
      const auto& b=t.bodies[i];
      auto& roll=t.discs[i].roll;
      // Motion across the surface gives the pattern a gentle roll.
      // Contact spin dominates it. Corrections and taps add no rotation.
      const float travel=.49f*b.vx+(i%2?.24f:-.24f)*b.vy;
      if(fabsf(travel)>.8f)
        roll+=travel*ToyPhysics::dt/(radius*(1.f+.35f*fabsf(b.omega)));
      if(roll>tau) roll-=tau;
      if(roll<0.f) roll+=tau;
    }
    debt-=8;
  }
  t.remainder=debt;
  const uint32_t period=music_ ? 120U : 32U;
  const uint32_t elapsed=now-t.drawn;
  if(elapsed<period) return;
  t.drawn=elapsed<period*2 ? t.drawn+period : now;

  const bool touchMode=drag || !t.imu;
  if(t.touchMode!=touchMode || t.lastAngle==1000 || now-t.readAt>=150){
    const int angle=level?0:int(lroundf(atan2f(gx,gy)*57.29578f));
    if(touchMode!=t.touchMode || std::abs(angle-t.lastAngle)>=2 || (!angle && t.lastAngle)){
      char text[36];
      snprintf(text,sizeof(text),"%s %d°",touchMode?"触控":"倾斜",angle);
      updateLabel(t.readout,text);
      t.lastAngle=angle;
      t.touchMode=touchMode;
    }
    t.readAt=now;
  }

  int sx=0,sy=0;
  bool changed=false;
  for(int i=0;i<kBodies;i++){
    const auto& b=t.bodies[i];
    auto& d=t.discs[i];
    const int x=lroundf(b.x),y=lroundf(b.y);
    sx+=x; sy+=y;
    const int phase=(int(lroundf((b.angle+d.roll)*(toySteps/tau)))+toySteps)%toySteps;
    if(phase!=d.phase){
      lv_image_set_src(d.sprite,&toy_icons[t.theme*3+(i+i/3)%3][phase]);
      d.phase=phase;
      ++t.view.turns;
      changed=true;
    }
    if(x!=d.x || y!=d.y){
      lv_obj_set_pos(d.sprite,x-radius,y-radius);
      d.x=x;d.y=y;
      changed=true;
    }
  }
  t.view.fx=lroundf(gx*64); t.view.fy=lroundf(gy*64);
  t.view.cx=sx/kBodies; t.view.cy=sy/kBodies;
  if(changed){
    ++t.view.frame;
    if(auto* timer=lv_display_get_refr_timer(nullptr)) lv_timer_ready(timer);
  }
}
