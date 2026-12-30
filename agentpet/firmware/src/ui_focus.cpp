#include "ui_manager.h"
#include "ui_widgets.h"
#include <cstdio>
#include <cstring>

using namespace Widgets;
static constexpr uint32_t session = 25 * 60000U;

void PetUiManager::buildPage6Pomodoro(lv_obj_t* p) {
  planner_.open=heading(p, "专注 & 健康守护", "个人计划  >");
  lv_obj_add_flag(planner_.open,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(planner_.open,10);
  textColor(planner_.open,0x258868);
  lv_obj_add_event_cb(planner_.open,onPlan,LV_EVENT_CLICKED,this);
  auto action = [this](lv_obj_t* parent, const char* label, int x, int y, int w, uint32_t color) {
    auto* b = box(parent, x, y, w, 34, 9);
    updateBackground(b, color);
    textColor(b, 0xFFFFFF);
    caption(b, label, 0, 0, &smallFont, LV_ALIGN_CENTER);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, onControl, LV_EVENT_CLICKED, this);
    return b;
  };
  auto* timer = surface(p, 14, 38, 292, 124);
  shift_=action(timer,"开始上班",7,14,80,0x157659);
  lv_obj_add_event_cb(shift_,onControl,LV_EVENT_PRESSED,this);
  meeting_=action(timer,"会议 30m",7,14,80,0x42617b);
  lv_obj_add_event_cb(meeting_,onControl,LV_EVENT_PRESSED,this);
  defer_=action(timer,"",205,14,80,0x48695e);
  setHidden(defer_,true);
  timer_lbl_ = caption(timer, "25:00", 0, 20, &timerFont, LV_ALIGN_TOP_MID);
  planner_.status=secondary(timer,"",0,54,LV_ALIGN_TOP_MID);
  textColor(timer_lbl_, 0xE8912D);
  start_btn_ = action(timer, "开始专注", 48, 77, 104, 0xCD741D);
  reset_btn_ = action(timer, "重置", 160, 77, 84, 0x73685F);
  for (int i = 0; i < 2; ++i) {
    auto& h = health_[i];
    auto* card = surface(p, 14 + 150 * i, 171, 142, 119);
    const uint32_t color = i ? 0x248362 : 0x187EB2;
    caption(card, i ? "起身拉伸" : "今日喝水", 10, 10);
    h.count = caption(card, "", -10, 10, &smallFont, LV_ALIGN_TOP_RIGHT);
    textColor(h.count, color);
    h.bar = track(card, 10, 34, 122, color);
    h.hint = secondary(card, "", 10, 49);
    h.later=action(card,"推迟 10 分钟",10,41,122,0x48695e);
    lv_obj_set_height(h.later,29);
    lv_obj_add_event_cb(h.later,onControl,LV_EVENT_PRESSED,this);
    setHidden(h.later,true);
    h.button = action(card, i ? "已起身活动" : "+1 喝一杯", 10, 75, 122, color);
  }
  const char* labels[] = {"声音开关", "顶部光弧", "音乐律动", "显示主题"};
  for (int i = 0; i < 4; ++i) {
    auto* c = switches_[i] = surface(p, 14 + 150 * (i % 2), 299 + 64 * (i / 2), 142, 56);
    caption(c, labels[i], 12, 8, &titleFont);
    switch_text_[i] = caption(c, "", 12, 31);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, onControl, LV_EVENT_CLICKED, this);
  }
  reminder_ = action(tiles_[0], "", 60, 102, 134, 0x258868);
  lv_obj_add_event_cb(reminder_, onControl, LV_EVENT_PRESSED, this);
  setHidden(reminder_, true);
  later_=action(tiles_[0],"10 分后",202,102,84,0x4b5a6e);
  lv_obj_add_event_cb(later_,onControl,LV_EVENT_PRESSED,this);
  lv_obj_add_event_cb(defer_,onControl,LV_EVENT_PRESSED,this);
  setHidden(later_,true);
  // Keep the health strip behind task alerts, speaker controls and modals.
  health_notice_=box(root_,5,2,232,32,9);
  caption(health_notice_,"",0,0,&smallFont,LV_ALIGN_CENTER);
  textColor(health_notice_,0xffffff);
  lv_obj_add_flag(health_notice_,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(health_notice_,onHealthNotice,LV_EVENT_PRESSED,this);
  lv_obj_add_event_cb(health_notice_,onHealthNotice,LV_EVENT_SHORT_CLICKED,this);
  setHidden(health_notice_,true);
}

void PetUiManager::onControl(lv_event_t* e) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto* target = lv_event_get_current_target(e);
  const auto now = lv_tick_get();
  if (target == ui.reminder_ || target == ui.later_ || target == ui.defer_) {
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
      ui.pressed_reminder_ = ui.reminder_kind_;
      return;
    }
    if (ui.pressed_reminder_ != ui.reminder_kind_ || ui.reminder_kind_ < 0) return;
  }
  if(target==ui.meeting_ || target==ui.shift_ || target==ui.health_[0].later || target==ui.health_[1].later) {
    if(lv_event_get_code(e)==LV_EVENT_PRESSED) {ui.pressed_shift_=ui.work_.phase();return;}
    if(ui.pressed_shift_!=ui.work_.phase()) return;
  }
  if(target==ui.shift_) {
    if(ui.work_.active() || ui.work_.phase()==Workday::Meeting) ui.work_.endToday();
    else ui.work_.start();
  } else if(target==ui.health_[0].later || target==ui.health_[1].later) {
    ui.work_.snooze(target==ui.health_[1].later);
  } else if(target==ui.meeting_) {
    ui.work_.toggleMeeting();
  } else if(target==ui.later_ || target==ui.defer_) {
    ui.work_.snooze(ui.reminder_kind_);
  } else if (target == ui.start_btn_) {
    if (!ui.time_left_) ui.time_left_ = session;
    ui.timer_running_ = !ui.timer_running_;
    ui.last_tick_ = now;
  } else if (target == ui.reset_btn_ || (target == ui.reminder_ && ui.reminder_kind_ == 2)) {
    ui.timer_running_ = false;
    ui.time_left_ = session;
  } else if (target == ui.switches_[0]) {
    if (!ui.volume_) {
      lv_obj_send_event(ui.volume_btn_, LV_EVENT_CLICKED, nullptr);
    } else {
      ui.mute_toggle_ = true;
    }
  } else if (target == ui.switches_[1]) {
    auto next=ui.lights_;
    next.enabled=!next.enabled;
    if(!ui.commitLights(next)) ui.tip("灯光保存失败");
  } else if (target == ui.switches_[2]) {
    ui.music_motion_ = !ui.music_motion_;
    ui.audioMeter(nullptr);
    ui.updateAccessory();
    ui.updateFace();
  } else if (target == ui.switches_[3]) {
    ui.setDarkTheme(!ui.dark_);
  } else {
    for (int i = 0; i < 2; ++i) {
      auto& h = ui.health_[i];
      if (target == h.button || (target == ui.reminder_ && ui.reminder_kind_ == i)) {
        ui.work_.complete(i);
      }
    }
  }
  ui.updateControls(now);
}

bool PetUiManager::takeMuteToggle() {
  const bool requested = mute_toggle_;
  mute_toggle_ = false;
  return requested;
}

void PetUiManager::updateDay(const PetState& s) {
  int y,m,d,hh,mm;
  if (s.weekday<7 && sscanf(s.date_str,"%4d-%2d-%2d",&y,&m,&d)==3 &&
      sscanf(s.time_str,"%2d:%2d",&hh,&mm)==2 && y>=2020 && m>=1 && m<=12 &&
      d>=1 && d<=31 && hh>=0 && hh<24 && mm>=0 && mm<60)
    work_.sync(y*10000+m*100+d,s.weekday,hh*60+mm);
  pairing_=s.pairing_code[0]!=0;
  if (muted_ != s.muted) {
    muted_ = s.muted;
    if (volumeOpen()) draft_muted_ = muted_ || !volume_;
    updateVolumeText();
  }
  updateControls(lv_tick_get());
}

void PetUiManager::updateControls(uint32_t /*now*/) {
  char text[64];
  const unsigned seconds = (time_left_ + 999) / 1000;
  snprintf(text, sizeof(text), "%02u:%02u", seconds / 60, seconds % 60);
  updateLabel(timer_lbl_, text);
  updateLabel(lv_obj_get_child(start_btn_, 0), timer_running_ ? "暂停" :
              !time_left_ ? "再来一轮" : time_left_ == session ? "开始专注" : "继续专注");
  updateWorkday();
  const bool enabled[] = {!muted_ && volume_ != 0, ledEnabled(), music_motion_, dark_};
  for (int i = 0; i < 4; ++i) {
    updateLabel(switch_text_[i], i == 3 ? (dark_ ? "夜间深色" : "白天浅暖") :
                i == 0 && !volume_ ? "音量为零" : enabled[i] ? "已开启" : "已关闭");
    textColor(switch_text_[i], enabled[i] || i == 3 ? (dark_ ? 0x4CE0B3 : 0x187458) :
              (dark_ ? 0xB4BFCE : 0x695C52));
  }
}

void PetUiManager::tick(uint32_t now) {
  const uint32_t elapsed = now - last_tick_;
  last_tick_ = now;
  if (timer_running_) {
    time_left_ = elapsed >= time_left_ ? 0 : time_left_ - elapsed;
    if (!time_left_) {
      timer_running_ = false;
      finished_=true;
      focus_ended_=now;
      tip("专注完成 · 休息一下");
    }
  }
  if(lightsOpen() && now-lamp_.lastDraw>=60) refreshLights(now);
  trackDrawer();
  animateBurn(now);
  if (tip_active_ && int32_t(now-tip_start_)>=2600) {
    tip_active_=false;
    if(!event_) setHidden(notice_,true);
  }
  if (happy_pet_ && int32_t(now-pet_start_)>=1450) {happy_pet_=false;updateFace();}
  if (modal() || scrolling()) return;
  if (now - last_health_ >= 250) {
    last_health_ = now;
    updateControls(now);
    if (page_idx_ == kSettings) refreshSettings(now);
  }
  if (page_idx_ == 0) animateFace(now);
  if (page_idx_ == 6) animateToy(now);
}
