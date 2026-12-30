#include "ui_manager.h"
#include "ui_widgets.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Widgets;
namespace {
constexpr uint32_t teal=0x16755e, blue=0x176f9a, slate=0x384d63;
void label(lv_obj_t* button,const char* s) {updateLabel(lv_obj_get_child(button,0),s);}
void at(char* s,size_t n,const char* fmt,int m){snprintf(s,n,fmt,m/60,m%60);}
}

void PetUiManager::planSaved(bool ok) {
  if(ok) work_.saved();
  if(save_error_!=!ok) {
    save_error_=!ok;
    updateWorkday();
  }
}

void PetUiManager::onHealthNotice(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  if(lv_event_get_code(e)==LV_EVENT_PRESSED) {ui.pressed_health_=ui.reminder_kind_; return;}
  if(ui.pressed_health_!=ui.reminder_kind_ || ui.reminder_kind_<0 || ui.activeAlert() ||
      ui.modal() || ui.scrolling() || ui.tip_active_ || ui.burnVisible()) return;
  ui.gotoPage(5);
}

void PetUiManager::updateWorkday() {
  if(!reminder_) return;
  const auto& w=work_;
  const auto& p=w.plan();
  const auto phase=w.phase();
  const bool meeting=phase==Workday::Meeting;
  const bool clear=!event_ && !pairing_ && !tip_active_ && !modal() && !burnVisible() &&
    !night_ && mood_!=PetMood::SLEEPING && mood_!=PetMood::WAITING && mood_!=PetMood::ERROR;
  const int kind=w.dueKind();
  const bool allow=clear && !timer_running_;
  // Prioritize focus completion for one minute. No stale "finished" card
  // can block automatic reminders for the rest of the day.
  const bool focusDone=!time_left_ && (kind<0 || lv_tick_elaps(focus_ended_)<60000);
  reminder_kind_=focusDone?2:(allow?kind:-1);
  const bool health=reminder_kind_==0 || reminder_kind_==1;
  setHidden(reminder_,reminder_kind_<0);
  setHidden(later_,!health);
  if(reminder_kind_>=0) {
    label(reminder_,focusDone?"专注完成 · 休息一下":kind?"已起身活动":"+1 喝一杯");
    updateBackground(reminder_,focusDone || kind==1 ? teal:blue);
    lv_obj_set_x(reminder_,focusDone?93:60);
  }
  const bool strip=health && page_idx_!=0 && page_idx_!=5;
  setHidden(health_notice_,!strip);
  if(strip) {
    updateBackground(health_notice_,kind?teal:blue);
    label(health_notice_,w.due(0)&&w.due(1)?"喝水和起身 · 查看 >":kind?"该起身活动了 · 查看 >":"该喝口水了 · 查看 >");
  }
  const uint8_t mask=(w.due(0)?1:0)|(w.due(1)?2:0);
  announced_ &= mask;
  if(health && !announced_ && !scrolling()) {
    if(p.sound && !quiet() && !music_) health_tone_=true;
    announced_=mask;
  } else if(announced_) announced_=mask;
  if(!health) health_tone_=false;
  const bool running=w.active() || meeting;
  setHidden(shift_,!p.manual || !w.synced());
  label(shift_,running?"结束工作":"开始上班");
  updateBackground(shift_,running?0x944833:teal);
  setHidden(meeting_,!running);
  lv_obj_set_x(meeting_,p.manual?205:7);
  label(meeting_,p.manual?(meeting?"继续工作":"暂停提醒"):(meeting?"结束会议":"会议 30m"));
  setHidden(defer_,p.manual || !health);
  if(health) label(defer_,kind?"起身 +10m":"喝水 +10m");
  char buf[96];
  if(save_error_) snprintf(buf,sizeof buf,"保存失败 · 正在重试");
  else if(!w.synced()) snprintf(buf,sizeof buf,"等待时间同步");
  else if(p.manual && meeting) snprintf(buf,sizeof buf,"已暂停 · 继续后重新计时");
  else if(phase==Workday::Ready) snprintf(buf,sizeof buf,"手动上下班 · 等待开始");
  else if(p.manual && w.active() && !timer_running_)
    snprintf(buf,sizeof buf,night_?"夜间勿扰 · 暂缓提示":"工作中 · 手动下班");
  else if(meeting) at(buf,sizeof buf,"会议中 · %02d:%02d 恢复",w.meetingUntil());
  else if(phase==Workday::Before) at(buf,sizeof buf,"%02d:%02d 开始提醒",p.start);
  else if(phase==Workday::Lunch) at(buf,sizeof buf,"午休 · %02d:%02d 重新计时",p.resume);
  else if(phase==Workday::OffDay) snprintf(buf,sizeof buf,"今天休息 · 仅记录");
  else if(!w.active()) snprintf(buf,sizeof buf,"今日已收工 · 仅记录");
  else if(timer_running_) snprintf(buf,sizeof buf,"专注期间暂缓提醒");
  else if(phase==Workday::Extra) at(buf,sizeof buf,"加班至 %02d:%02d",w.close());
  else {
    int end=w.boundary();
    snprintf(buf,sizeof buf,"工作中 · %02d:%02d %s",end/60,end%60,end==p.pause && p.lunch?"午休":"收工");
  }
  updateLabel(planner_.status,buf);
  for(int i=0;i<2;++i) {
    auto& h=health_[i];
    if(!i && p.goal) snprintf(buf,sizeof buf,"%u / %u 杯",w.count(i),p.goal);
    else snprintf(buf,sizeof buf,i?"%u 次":"%u 杯",w.count(i));
    updateLabel(h.count,buf);
    const int remaining=int(w.next(i))-w.minute();
    const int pct=!i && p.goal ? 100*w.count(i)/p.goal :
      (w.active() && p.interval[i] ? 100-100*remaining/p.interval[i] : 0);
    progress(h.bar,pct);
    if(!w.synced()) snprintf(buf,sizeof buf,"等待同步");
    else if(!p.interval[i]) snprintf(buf,sizeof buf,"仅记录");
    else if(w.reached(i)) snprintf(buf,sizeof buf,"今日目标已完成");
    else if(phase==Workday::Ready || (p.manual && meeting)) snprintf(buf,sizeof buf,"间隔 %u 分钟",p.interval[i]);
    else if(meeting) at(buf,sizeof buf,"%02d:%02d 恢复提醒",w.meetingUntil());
    else if(phase==Workday::Lunch && p.resume+p.interval[i]>=w.close()) snprintf(buf,sizeof buf,"今日提醒结束");
    else if(phase==Workday::Lunch) at(buf,sizeof buf,"午休后 %02d:%02d",p.resume+p.interval[i]);
    else if(phase==Workday::Before && p.start+p.interval[i]>=w.boundary()) snprintf(buf,sizeof buf,"本段无提醒");
    else if(phase==Workday::Before) at(buf,sizeof buf,"预计 %02d:%02d",p.start+p.interval[i]);
    else if(!w.active()) snprintf(buf,sizeof buf,"今日提醒结束");
    else if(w.due(i)) snprintf(buf,sizeof buf,timer_running_?"专注后提醒":i?"该起身活动了":"该喝口水了");
    else if(w.next(i)>=w.boundary()) snprintf(buf,sizeof buf,p.lunch && w.boundary()==p.pause?"午休后重新计时":"本段提醒结束");
    else at(buf,sizeof buf,"下次 %02d:%02d",w.next(i));
    const bool canDelay=p.manual && w.due(i) && !timer_running_;
    setHidden(h.hint,canDelay);
    setHidden(h.later,!canDelay);
    updateLabel(h.hint,buf);
    // While the clock is waiting for sync the disabled button must let
    // its tile receive the complete swipe, including the original press.
    lv_obj_update_flag(h.button,LV_OBJ_FLAG_CLICKABLE,w.synced());
    lv_obj_set_state(h.button,LV_STATE_DISABLED,!w.synced());
    updateBackground(h.button,!w.synced()?0x707b84:i?teal:blue);
  }
}


void PetUiManager::buildPlanner() {
  auto& v=planner_;
  auto* page=v.panel=box(root_,0,0,320,480,0);
  updateBackground(page,0x111d2c);
  textColor(page,0xf2f6ff);
  lv_obj_add_flag(page,LV_OBJ_FLAG_CLICKABLE);
  auto button=[this](lv_obj_t* parent,int x,int y,int width,int height,const char* name,uint32_t color){
    auto* obj=box(parent,x,y,width,height,10);
    updateBackground(obj,color);
    caption(obj,name,0,0,&smallFont,LV_ALIGN_CENTER);
    lv_obj_add_flag(obj,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj,onPlan,LV_EVENT_CLICKED,this);
    return obj;
  };
  caption(page,"个人计划",16,17,&titleFont);
  v.mode=button(page,105,8,112,36,"手动 · 切换",blue);
  v.cancel=button(page,229,8,76,36,"取消",slate);
  v.tabs[0]=button(page,14,55,142,38,"工作时段",slate);
  v.tabs[1]=button(page,164,55,142,38,"提醒偏好",slate);
  v.daybox=box(page,14,105,292,40,0);
  lv_obj_set_style_bg_opa(v.daybox,0,0);
  const char* days[]={"一","二","三","四","五","六","日"};
  for(int i=0;i<7;++i) v.days[i]=button(v.daybox,i*42,0,39,40,days[i],slate);
  v.end=button(page,14,105,142,40,"今天收工",0x734638);
  v.extend=button(page,164,105,142,40,"今天 +1 小时",slate);
  for(int i=0;i<4;++i) {
    const int row=155+i*48;
    v.names[i]=caption(page,"",18,row+12);
    v.minus[i]=button(page,116,row,44,40,"-",slate);
    v.values[i]=caption(page,"",51,row+12,&smallFont,LV_ALIGN_TOP_MID);
    v.plus[i]=button(page,262,row,44,40,"+",slate);
  }
  v.demo=button(page,14,299,292,40,"模拟上班一天  >",blue);
  v.toggle=button(page,14,351,292,36,"",slate);
  v.hint=caption(page,"",0,396,&smallFont,LV_ALIGN_TOP_MID);
  v.save=button(page,14,422,292,44,"保存计划",teal);

  auto* manual=v.manualBox=box(page,14,105,292,283,14);
  updateBackground(manual,0x1d3045);
  lv_obj_add_flag(manual,LV_OBJ_FLAG_CLICKABLE);
  caption(manual,"手动上下班",16,17,&titleFont);
  const char* titles[]={"到工位 · 开始上班","开会或午休 · 暂停提醒","下班 · 结束工作"};
  const char* captions[]={"每天自己决定什么时候开始","点继续工作 · 两项从头计时","保留今日记录 · 明天手动开始"};
  for(int i=0;i<3;i++){
    auto* t=caption(manual,titles[i],16,60+i*71,&titleFont);
    textColor(t,0x8ee0bd);
    auto* line=caption(manual,captions[i],16,86+i*71);
    textColor(line,0xd5e0ea);
  }

  // Simulation is isolated from the running clock, real daily log and NVS.
  auto* trial=v.trial=box(page,0,0,320,480,0);
  lv_obj_add_flag(trial,LV_OBJ_FLAG_CLICKABLE);
  updateBackground(trial,0x111d2c);
  caption(trial,"模拟工作日",16,18,&titleFont);
  v.back=button(trial,229,8,76,36,"退出",slate);
  v.time=caption(trial,"",0,58,&timerFont,LV_ALIGN_TOP_MID);
  textColor(v.time,0x8ee0bd);
  v.phase=caption(trial,"",0,106,&titleFont,LV_ALIGN_TOP_MID);
  for(int i=0;i<2;i++){
    int x=14+i*150;
    auto* card=box(trial,x,146,142,138,14);
    updateBackground(card,0x1d3045);
    caption(card,i?"起身活动":"喝水",0,12,&titleFont,LV_ALIGN_TOP_MID);
    v.log[i]=caption(card,"",0,44,&smallFont,LV_ALIGN_TOP_MID);
    v.done[i]=button(card,9,83,124,44,i?"已起身活动":"+1 喝一杯",i?teal:blue);
  }
  v.snooze=button(trial,14,300,142,42,"稍后 10 分钟",slate);
  v.meeting=button(trial,164,300,142,42,"会议 30 分钟",slate);
  v.advance=button(trial,14,355,292,48,"下一次提醒",teal);
  v.trialStop=button(trial,215,355,91,48,"结束工作",0x854736);
  v.again=button(trial,14,417,78,42,"重新开始",slate);
  auto* tip=caption(trial,"仅模拟 · 不记入今日打卡",109,430);
  textColor(tip,0xb5cdda);
  setHidden(trial,true);
}
void PetUiManager::updatePlanner() {
  auto& v=planner_;
  auto& p=v.draft;
  const bool prefs=v.prefs;
  label(v.mode,p.manual?"手动 · 切换":"自动 · 切换");
  label(v.tabs[0],p.manual?"手动上下班":"工作时段");
  setHidden(v.manualBox,prefs || !p.manual);
  setHidden(v.daybox,prefs || p.manual);
  setHidden(v.toggle,!prefs && p.manual);
  setHidden(v.demo,!prefs);
  setHidden(v.end,!prefs || p.manual);
  setHidden(v.extend,!prefs || p.manual);
  lv_obj_set_y(v.demo,p.manual?105:299);
  label(v.extend,work_.phase()==Workday::Stopped?"恢复今天":"今天 +1 小时");
  for(int i=0;i<2;i++) updateBackground(v.tabs[i],i==int(prefs)?teal:slate);
  for(int i=0;i<7;i++) updateBackground(v.days[i],(p.days&(1u<<i))?blue:slate);
  const char* names[2][4]={{"开始工作","下班","午休开始","午休结束"},
                          {"喝水间隔","起身间隔","喝水目标","稍后提醒"}};
  char s[48];
  const int times[]={p.start,p.finish,p.pause,p.resume};
  for(int i=0;i<4;++i) {
    bool locked=prefs?i==3:(!p.lunch && i>=2);
    const bool hidden=(!prefs && p.manual) || (prefs && i==3 && !p.manual);
    if(hidden) locked=true;
    setHidden(v.names[i],hidden);
    setHidden(v.values[i],hidden);
    setHidden(v.minus[i],locked);setHidden(v.plus[i],locked);
    updateLabel(v.names[i],names[prefs][i]);
    if(!prefs && locked) snprintf(s,sizeof s,"关闭");
    else if(!prefs) at(s,sizeof s,"%02d:%02d",times[i]);
    else if(i<2 && p.interval[i]) snprintf(s,sizeof s,"%u 分钟",p.interval[i]);
    else if(i<2) snprintf(s,sizeof s,"仅记录");
    else if(i==2 && p.goal) snprintf(s,sizeof s,"%u 杯",p.goal);
    else snprintf(s,sizeof s,i==2?"不限":"10 分钟");
    updateLabel(v.values[i],s);
  }
  label(v.toggle,prefs?(p.sound?"提示音 · 已开启":"提示音 · 仅屏幕提醒"):(p.lunch?"午休 · 已开启":"午休 · 已关闭"));
  updateBackground(v.toggle,(prefs?p.sound:p.lunch)?teal:slate);
  updateLabel(v.hint,p.manual?(prefs?"点模拟可先试跑 · 退出后再保存":"点上方手动切换为按星期自动提醒"):!p.valid()?"请检查时段先后和午休范围":prefs?"收工和延长仅今天有效 · 立即执行":
    !p.days?"未选工作日 · 仅手动开启":"蓝色为工作日 · 每次调整 15 分钟");
  textColor(v.hint,p.valid()?0xb5cdda:0xffb979);
  updateBackground(v.save,p.valid()?teal:slate);
}

void PetUiManager::onPlan(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto& v=ui.planner_;
  auto& p=v.draft;
  auto* item=lv_event_get_current_target(e);
  if(ui.tryingPlan()) {
    if(item==v.back) {
      setHidden(v.trial,true);
      if(v.previewOnly) setHidden(v.panel,true);
      ui.updateWorkday();
    } else ui.trialStep(static_cast<lv_obj_t*>(item));
    return;
  }
  if(item==v.demo) {
    if(!p.valid() || (!p.manual && !p.days)) {updateLabel(v.hint,"请先选择工作日和有效时段");return;}
    ui.trialStep(v.again);
    return;
  }
  if(item==v.open) {
    if(!v.panel) ui.buildPlanner();
    p=ui.work_.plan();
    v.prefs=v.previewOnly=false;
    setHidden(v.panel,false);
    ui.updatePlanner();
    return;
  }
  if(item==v.cancel || item==v.save || item==v.end || item==v.extend) {
    if(item==v.save && !ui.work_.configure(p)) {ui.updatePlanner();return;}
    if(item==v.end || item==v.extend) {
      if(memcmp(&p,&ui.work_.plan(),sizeof(p))) {updateLabel(v.hint,"请先保存已修改的计划");return;}
      if(!ui.work_.synced()) {updateLabel(v.hint,"等待时间同步");return;}
      if(item==v.end) ui.work_.endToday();
      else if(!ui.work_.extend()) {updateLabel(v.hint,"午休、上班前或夜间暂不延长");return;}
    }
    setHidden(v.panel,true);
    ui.updateWorkday();
    return;
  }
  if(item==v.mode) p.manual=!p.manual;
  if(item==v.tabs[0] || item==v.tabs[1]) v.prefs=item==v.tabs[1];
  if(item==v.toggle) {
    if(v.prefs) p.sound=!p.sound;
    else p.lunch=!p.lunch;
  }
  for(int i=0;i<7;i++) if(item==v.days[i]) p.days^=(1u<<i);
  auto clamp=[](int value,int lo,int hi){return value<lo?lo:value>hi?hi:value;};
  for(int i=0;i<4;++i) {
    int step=(item==v.minus[i]?-1:item==v.plus[i]?1:0);
    if(!step) continue;
    if(!v.prefs) {
      uint16_t* times[]={&p.start,&p.finish,&p.pause,&p.resume};
      *times[i]=clamp(int(*times[i])+15*step,450,1410);
    } else if(i<2) {
      int next=p.interval[i]+step*5;
      p.interval[i]=next<15?(step>0?15:0):clamp(next,15,180);
    } else if(i==2) p.goal=clamp(int(p.goal)+step,0,20);
  }
  ui.updatePlanner();
}

namespace {
int nextStep(const Workday& w) {
  if(w.plan().manual && w.phase()==Workday::Meeting) return w.minute()+30<1440?w.minute()+30:-1;
  if(w.phase()==Workday::Lunch) return w.plan().resume;
  if(w.phase()==Workday::Meeting) return w.meetingUntil();
  if(!w.active()) return -1;
  int next=w.boundary();
  for(int i=0;i<2;i++)
    if(!w.reached(i) && w.next(i)>w.minute() && w.next(i)<next) next=w.next(i);
  return next<1440?next:-1;
}
}
void PetUiManager::trialStep(lv_obj_t* target) {
  auto& v=planner_;
  Workday& w=v.example;
  if(target==v.again) {
    w=Workday{};
    w.configure(v.draft);
    v.sampleDay=0;
    while(v.sampleDay<6 && !(v.draft.days&(1<<v.sampleDay))) ++v.sampleDay;
    w.sync(20261221+v.sampleDay,v.sampleDay,v.draft.manual?600:v.draft.start);
    setHidden(v.trial,false);
  } else if(target==v.done[0] || target==v.done[1]) w.complete(target==v.done[1]);
  else if(target==v.trialStop) w.endToday();
  else if(target==v.meeting) w.toggleMeeting();
  else if(target==v.snooze) w.snooze(w.dueKind());
  else if(target==v.advance) {
    int next=nextStep(w);
    if(next>=0) w.sync(20261221+v.sampleDay,v.sampleDay,next);
    else if(w.plan().manual) w.start();
    else w.extend();
  }
  updateTrial();
}
void PetUiManager::updateTrial() {
  auto& v=planner_;
  const Workday& w=v.example;
  const bool meeting=w.phase()==Workday::Meeting;
  int next=nextStep(w);
  char s[80];
  at(s,sizeof s,"%02d:%02d",w.minute());
  updateLabel(v.time,s);
  const bool manual=w.plan().manual;
  const bool running=w.active() || meeting;
  updateLabel(v.phase,w.phase()==Workday::Ready?"到工位 · 点开始上班":manual && meeting?"暂停中 · 手动继续":meeting?"会议中 · 暂停提醒":w.phase()==Workday::Lunch?"午休 · 暂停提醒":
    !w.active()?"已下班 · 停止提醒":w.due(0) && w.due(1)?"该喝水和起身了":
    w.due(0)?"该喝口水了":w.due(1)?"该起身活动了":"工作中");
  for(int i=0;i<2;i++) {
    char line[48];
    if(w.reached(i)) snprintf(line,sizeof line,"已达目标");
    else if(!w.plan().interval[i]) snprintf(line,sizeof line,"仅记录");
    else if(meeting || w.phase()==Workday::Lunch) snprintf(line,sizeof line,"暂停提醒");
    else if(w.due(i)) snprintf(line,sizeof line,"待确认");
    else if(w.phase()==Workday::Ready) snprintf(line,sizeof line,"%u 分钟",w.plan().interval[i]);
    else if(!w.active() || w.next(i)>=w.boundary()) snprintf(line,sizeof line,"本段结束");
    else at(line,sizeof line,"%02d:%02d",w.next(i));
    snprintf(s,sizeof s,"%u %s · %s",w.count(i),i?"次":"杯",line);
    updateLabel(v.log[i],s);
    textColor(v.log[i],w.due(i)?0xffc585:0xd1e1ee);
  }
  setHidden(v.snooze,w.dueKind()<0);
  if(w.dueKind()>=0) label(v.snooze,w.dueKind()?"起身推迟 10 分钟":"喝水推迟 10 分钟");
  setHidden(v.meeting,!meeting && !w.active());
  label(v.meeting,manual?(meeting?"继续工作":"暂停提醒"):(meeting?"提前结束会议":"会议 30 分钟"));
  setHidden(v.trialStop,!manual || !running);
  lv_obj_set_width(v.advance,manual && running?193:292);
  if(manual && !running) snprintf(s,sizeof s,"开始上班");
  else if(next<0) snprintf(s,sizeof s,"模拟加班 1 小时");
  else at(s,sizeof s,"下一步   %02d:%02d   >",next);
  label(v.advance,s);
  setHidden(v.advance,manual?(running && next<0):(next<0 && w.minute()>=1410));
}

// USB can only exercise visible buttons in its own isolated example.
void PetUiManager::advancePreview(const char* action) {
  if(!previewDay() || !action) return;
  auto& v=planner_;
  lv_obj_t* target=!strcmp(action,"next")?v.advance:!strcmp(action,"drink")?v.done[0]:
    !strcmp(action,"stand")?v.done[1]:!strcmp(action,"later")?v.snooze:
    !strcmp(action,"pause")?v.meeting:!strcmp(action,"end")?v.trialStop:nullptr;
  if(target && !lv_obj_has_flag(target,LV_OBJ_FLAG_HIDDEN)) trialStep(target);
}

void PetUiManager::previewPlan(bool show) {
  auto& v=planner_;
  if(!show) {
    if(tryingPlan() && v.previewOnly) {
      setHidden(v.trial,true);
      setHidden(v.panel,true);
      updateWorkday();
    }
    return;
  }
  if(modal() || scrolling() || event_ || (!work_.plan().manual && !work_.plan().days)) return;
  if(!v.panel) buildPlanner();
  v.draft=work_.plan();
  v.prefs=v.previewOnly=true;
  setHidden(v.panel,false);
  updatePlanner();
  trialStep(v.again);
}
