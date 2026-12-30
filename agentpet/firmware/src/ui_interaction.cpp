#include "ui_manager.h"
#include "ui_widgets.h"
#include <cstdio>
#include <cstring>

using namespace Widgets;

void PetUiManager::buildInteraction() {
  for (int i=0; i<12; ++i) {
    levels_[i]=box(face_,107+i*9,130,6,2,2);
    updateBackground(levels_[i],i<4 ? 0x239986 : i<8 ? 0xd69338 : 0xc37055);
    setHidden(levels_[i],true);
  }
  // End at the volume button. The Wi-Fi mark and battery must be fully
  // covered, including when USB is connected without a battery.
  notice_=box(root_,5,2,237,32,9);
  textColor(notice_,0xffffff);
  notice_text_=caption(notice_,"",0,0,&smallFont,LV_ALIGN_CENTER);
  lv_obj_add_flag(notice_,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(notice_,onNotice,LV_EVENT_PRESSED,this);
  lv_obj_add_event_cb(notice_,onNotice,LV_EVENT_SHORT_CLICKED,this);
  setHidden(notice_,true);
  info_=box(root_,0,0,320,480,0);
  updateBackground(info_,0x152334);
  textColor(info_,0xedf4ff);
  caption(info_,"设备状态",22,24,&titleFont);
  caption(info_,"点空白处返回",-22,25,&smallFont,LV_ALIGN_TOP_RIGHT);
  for (int i=0;i<7;++i) info_lines_[i]=caption(info_,"",23,75+i*36);
  caption(info_,"23:30 - 07:30   提醒静音",23,335);
  caption(info_,"主题选自动 · 19:00 变深 / 07:00 变浅",23,364);
  refresh_switch_=box(info_,20,405,280,48,12);
  updateBackground(refresh_switch_,0x2a5469);
  caption(refresh_switch_,"",0,0,&smallFont,LV_ALIGN_CENTER);
  lv_obj_add_flag(info_,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(refresh_switch_,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(info_,onInfo,LV_EVENT_SHORT_CLICKED,this);
  lv_obj_add_event_cb(refresh_switch_,onInfo,LV_EVENT_SHORT_CLICKED,this);
  setHidden(info_,true);
}

bool PetUiManager::infoOpen() const { return info_ && !lv_obj_has_flag(info_,LV_OBJ_FLAG_HIDDEN); }
bool PetUiManager::noticeVisible() const { return notice_ && !lv_obj_has_flag(notice_,LV_OBJ_FLAG_HIDDEN); }

void PetUiManager::onInfo(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto* target=lv_event_get_current_target(e);
  if(target==ui.refresh_switch_) ui.full_refresh_=!ui.full_refresh_;
  else {
    ui.settings_.armed=false;
    ui.refreshSettings(lv_tick_get());
    setHidden(ui.info_,target==ui.info_);
  }
  updateLabel(lv_obj_get_child(ui.refresh_switch_,0),ui.full_refresh_ ?
              "整屏刷新 · 点此开启局部刷新" : "局部刷新 · 点此切回整屏刷新");
}

void PetUiManager::diagnostics(uint32_t age,uint32_t cost,int rows) {
  if(!infoOpen()) return;
  char buf[80];
  if(age==UINT32_MAX) snprintf(buf,sizeof buf,"心跳   等待首次同步");
  else snprintf(buf,sizeof buf,"上次心跳   %lu 秒前",(unsigned long)age);
  updateLabel(info_lines_[4],buf);
  snprintf(buf,sizeof buf,"最近刷新   %d 行    %lu ms",rows,(unsigned long)cost);
  updateLabel(info_lines_[5],buf);
  snprintf(buf,sizeof buf,"主题   %s    提醒   %s",!theme_mode_?"自动":dark_?"深色":"浅色",
           night_?"夜间勿扰":quiet()?"静音":"开启");
  updateLabel(info_lines_[6],buf);
}

void PetUiManager::clockMode(const PetState& s) {
  int h,m;
  if(sscanf(s.time_str,"%d:%d",&h,&m)==2 && h>=0 && h<24 && m>=0 && m<60) {
    lamp_.clock=true;
    night_=h*60+m>=1410 || h*60+m<450;
    timed_dark_=h>=19 || h<7;
    if(theme_mode_==Automatic && timed_dark_!=dark_) {
      applyMode();
      refreshSettings(lv_tick_get());
    }
  }
  char buf[96];
  snprintf(buf,sizeof buf,"固件   " PET_VERSION "     Bridge   %.11s",*s.bridge_version?s.bridge_version:"--");
  updateLabel(info_lines_[0],buf);
  snprintf(buf,sizeof buf,"同步   %s    Wi-Fi   %s",!s.link_live ? "离线":s.wireless?"无线":"USB",
           s.rssi?"已入网":s.paired?"未入网":"未配对");
  updateLabel(info_lines_[1],buf);
  auto showAge=[&](int line,const char* name,int seconds,bool stale) {
    if(seconds<0) snprintf(buf,sizeof buf,"%s   等待同步",name);
    else snprintf(buf,sizeof buf,"%s   %s    %d 分 %d 秒前",name,stale?"缓存":"已更新",seconds/60,seconds%60);
    updateLabel(info_lines_[line],buf);
  };
  showAge(2,"额度",s.ap_age,s.ap_stale);
  showAge(3,"天气",s.weather_age,s.weather_stale);
}
void PetUiManager::applyMode() {
  const bool dark=theme_mode_==Automatic ? timed_dark_ : theme_mode_==Dark;
  if(dark_==dark) return;
  dark_=dark;
  applyThemeColors();
  // Force one complete repaint, even if the current tile used only inherited styles.
  lv_obj_invalidate(root_);
}

void PetUiManager::setThemeMode(uint8_t mode) {
  if(mode>Dark) mode=Automatic;
  if(mode==theme_mode_) return;
  theme_mode_=mode;
  ++theme_changes_;
  applyMode();
  // Automatic and manual may resolve to the same color at this hour.
  refreshSettings(lv_tick_get());
}

void PetUiManager::cancelBurn() {
  burn_.active=false;
  setHidden(burn_.overlay,true);
}
void PetUiManager::tip(const char* text) {
  if(event_ || modal()) return;
  tip_active_=true;
  tip_start_=lv_tick_get();
  updateBackground(notice_,0x24655b);
  fitLine(notice_text_,text,220);
  setHidden(notice_,false);
}
void PetUiManager::refreshNotice(const PetState& s) {
  if(s.alert_id && s.alert_id==local_read_) ack_=local_read_;
  event_=s.link_live && s.alert_id!=local_read_ ? s.alert_id:0;
  if(s.pairing_code[0]) {event_=0;tip_active_=false;}
  if(!event_) {
    if(!tip_active_) setHidden(notice_,true);
    return;
  }
  tip_active_=false;
  cancelBurn();
  detail_page_=s.alert_page==4?3:2;
  bool error=!strcmp(s.alert_kind,"error"), done=!strcmp(s.alert_kind,"done");
  const char* label=error? "异常" : done? "完成" : !strcmp(s.alert_kind,"check")? "待核实" :
                    detail_page_==3?"已暂停":"待审批";
  char buf[96];
  snprintf(buf,sizeof buf,"%.15s %s · 查看 >",s.alert_tool,label);
  updateBackground(notice_,error?0xab383f:done?0x137361:0x964909);
  fitLine(notice_text_,buf,220);
  setHidden(notice_,false);
}
bool PetUiManager::acknowledge() {
  if(!event_) return false;
  ack_=local_read_=event_;
  event_=0;
  setHidden(notice_,true);
  return true;
}
uint32_t PetUiManager::takeAck() {uint32_t id=ack_; ack_=0; return id;}
bool PetUiManager::takeFinish() {bool value=finished_; finished_=false; return value;}
void PetUiManager::onNotice(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  if(lv_event_get_code(e)==LV_EVENT_PRESSED) { ui.pressed_id_=ui.event_; return; }
  if(ui.pressed_id_!=ui.event_ || ui.modal() || ui.scrolling()) return;
  if(ui.acknowledge()) ui.gotoPage(ui.detail_page_);
  else {ui.tip_active_=false;setHidden(ui.notice_,true);}
}
bool PetUiManager::sideClick() {
  if(modal() || scrolling()) return false;
  if(acknowledge()) return true;
  if(burnVisible()) {cancelBurn();return false;}
  if(tip_active_) {tip_active_=false;setHidden(notice_,true);return false;}
  if(page_idx_==0 && reminder_kind_>=0) {
    pressed_reminder_=reminder_kind_;
    lv_obj_send_event(reminder_,LV_EVENT_CLICKED,nullptr);
  }
  else nextPage();
  return false;
}
void PetUiManager::sideHold() {
  if(modal() || scrolling() || burnVisible() || event_) return;
  if(page_idx_==5) lv_obj_send_event(start_btn_,LV_EVENT_CLICKED,nullptr);
  else if(page_idx_==kToy) selectToy((toy_.theme+1)%3);
  else setDarkTheme(!dark_);
}
void PetUiManager::pet(bool shake) {
  if(page_idx_!=0 || modal() || scrolling() || burnVisible() || event_ || night_ ||
     mood_==PetMood::ERROR || mood_==PetMood::WAITING || mood_==PetMood::SLEEPING) return;
  if(shake && !music_ && weekday_<7) {
    // Shake previews another accessory, leaving the saved choice alone.
    accessory_idx_=(accessory_idx_+1)%7;
    updateAccessory();
  }
  ++pets_;
  happy_pet_=true;
  pet_start_=lv_tick_get();
  updateFace();
}
void PetUiManager::audioMeter(const uint8_t* bands) {
  bool show=music_ && music_motion_ && bands;
  if(show && (page_idx_ || modal() || scrolling() || lv_tick_elaps(last_meter_)<80)) return;
  last_meter_=lv_tick_get();
  int peak=0;
  for(int i=0;i<12;i++) {
    auto* bar=levels_[i];
    setHidden(bar,!show);
    if(!show) continue;
    int h=2+bands[i]/17;
    if(bands[i]>peak) peak=bands[i];
    lv_obj_set_y(bar,132-h);
    lv_obj_set_height(bar,h);
  }
  energy_=show?(energy_+2*peak)/3:0;
}
