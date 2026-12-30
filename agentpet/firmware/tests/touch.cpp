// Exercise the production input path with synthetic controller samples.
// No board, network, real credentials, or speaker is used by this executable.
#include "ui_manager.h"
#include "touch_filter.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static PetUiManager ui;
static PetState state;
static TouchFilter filter;
static lv_indev_t* input;
static TouchFilter::Sample sample;
static int px, py, restarts, scans, joins, previews, saves;
static bool asleep, joinOk, restartOk, failSave;
static uint16_t frame[320 * 480];
static void read(lv_indev_t* i, lv_indev_data_t* data) {
  filter.read(i, data, lv_tick_get(), sample, px, py, asleep, ui.keyboardOpen());
}
static void step(TouchFilter::Sample s, int x=0, int y=0, int ms=10) {
  px=x; py=y; sample=s;
  lv_tick_inc(ms);
  lv_indev_read(input);
  ui.tick(lv_tick_get());
  lv_refr_now(nullptr);
}
static void down(int x, int y) { step(TouchFilter::Down, x, y); }
static void up(int n=5) { while (n--) step(TouchFilter::Up); }
static void wait(unsigned ms=230) {
  assert(!filter.busy());
  lv_tick_inc(ms); ui.tick(lv_tick_get());
  lv_timer_handler();
  lv_refr_now(nullptr);
}
static void tap(int x, int y) { wait(); down(x,y); down(x,y); up(); }
static void split(int x,int y) {
  wait();
  auto raw=filter.raw, accepted=filter.accepted;
  down(x,y); up(); down(x+2,y); up(); down(x-2,y+2); up();
  assert(filter.raw==raw+3 && filter.accepted==accepted+1);
}
static bool label(const char* text,lv_obj_t* obj=lv_screen_active()) {
  if (lv_obj_has_flag(obj,LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(obj,&lv_label_class)) return !strcmp(text,lv_label_get_text(obj));
  for(unsigned n=0;n<lv_obj_get_child_count(obj);++n)
    if(label(text,lv_obj_get_child(obj,n))) return true;
  return false;
}
static void shot(const char* path) {
  auto* f=fopen(path,"wb");
  assert(f && fwrite(frame,1,sizeof frame,f)==sizeof frame); fclose(f);
}
static void page(unsigned id) {
  assert(!ui.modal());
  ui.gotoPage(id);
  wait();
  assert(ui.currentPage()==id);
}
static void swipe(int from,int to,int y) {
  wait();
  for (int j=0;j<=10;j++) {
    down(from+(to-from)*j/10,y);
    if (j==5) { step(TouchFilter::Invalid); up(1); }
  }
  up(); for(int i=0;i<28;i++) wait(20);
}
static void setup() {
  lv_init();
  alignas(16) static uint8_t extra[96 * 1024];
  assert(lv_mem_add_pool(extra, sizeof(extra)));
  auto* d=lv_display_create(320,480);
  lv_display_set_buffers(d,frame,nullptr,sizeof frame,LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(d,[](lv_display_t* d,const lv_area_t*,uint8_t*){lv_display_flush_ready(d);});
  input=lv_indev_create();
  lv_indev_set_type(input,LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input,read);
  filter.attach(input);
  ui.init(70,[](uint8_t){++previews;return true;},[](uint8_t){++saves; return !failSave;});
  ui.configureSettings({[](){++scans;return true;},
    [](const char* name,const char* password) {
      assert(!strcmp(name,"Test6") && !strcmp(password,"qqwwqqww"));
      ++joins;return joinOk;
    },[](){++restarts;return restartOk;}},100,7);
  state.weekday=1; state.link_live=state.paired=true;
  strcpy(state.time_str,"13:28"); strcpy(state.date_str,"2026-12-29");
  ui.applyState(state); page(7);
}
static void controllerFrames() {
  // Replay idle reports interleaved with the first point on the actual button.
  uint8_t idle[14], first[14] = {0,1,0x80,155,1,73};
  memset(idle,0xff,sizeof idle);
  auto report = [](const uint8_t (&bytes)[14]) {
    int16_t x=0,y=0;
    auto kind=filter.decode(bytes,x,y,320,480);
    step(kind,x,y);
  };
  for(int i=0;i<60;i++) report(idle);
  assert(!filter.busy() && !filter.raw);
  for (int i=0;i<6;i++) { report(first);report(idle);report(idle); }
  for(int i=0;i<30;i++) report(idle);
  assert(filter.raw==6 && filter.releases==1 && !filter.busy() && ui.accessoryChoice()==2);
  first[2]=1; first[3]=8;report(first);
  for(int i=0;i<30;i++) report(idle);
  assert(filter.releases==2 && ui.accessoryChoice()==7 && ui.accessoryIndex()==1);
  wait();report(first);
  for(int i=0;i<45;i++) step(TouchFilter::Invalid);
  assert(!filter.busy() && ui.accessoryChoice()==7);
  report(first);up();assert(ui.accessoryChoice()==1);
  wait(); report(first);up();assert(ui.accessoryChoice()==7);
  puts("PASS: full AXS15231B idle FF frame, intermittent contact, release, next contact and sustained I2C fault recovery");
}
static void accessories() {
  assert(ui.accessoryChoice()==7 && ui.accessoryIndex()==1);
  const auto changes=ui.accessoryChanges();
  split(156,328);
  assert(ui.accessoryChanges()==changes+1 && ui.accessoryChoice()==2 && ui.accessoryIndex()==2);
  shot(".pio/style-off.rgb");
  // A different button should respond immediately, even in the echo window.
  down(269,341);up();
  assert(ui.accessoryChoice()==7 && ui.accessoryIndex()==1);
  shot(".pio/style-on.rgb");
  split(262,330);
  assert(ui.accessoryChoice()==1 && ui.accessoryChanges()==changes+3);
  state.weekday=2;
  for (int j=0;j<10;j++) {wait(1000);ui.applyState(state);}
  assert(ui.accessoryIndex()==1 && ui.accessoryChoice()==1);
  split(224,318); assert(ui.accessoryIndex()==2 && ui.accessoryChoice()==7);
  state.weekday=3; ui.applyState(state);
  assert(ui.accessoryIndex()==3 && ui.accessoryChoice()==7);
  for(int i=1;i<=7;i++) {
    split(63,343);
    assert(ui.accessoryChoice()==(3+i)%7);
  }
  // Read failures and partial lifts shorter than a click stay in one press.
  wait(); down(145,324); up(2); down(147,325);
  for(int i=0;i<7;i++) step(TouchFilter::Invalid);
  down(145,324); up();
  assert(ui.accessoryChoice()==4);
  wait();down(145,324);
  for(int i=0;i<13;i++) step(TouchFilter::Invalid);
  down(145,324);up();
  assert(ui.accessoryChoice()==4);
  wait();down(145,324);step(TouchFilter::Multi);down(145,324);up();
  assert(ui.accessoryChoice()==4);
  wait();asleep=true;down(145,324);asleep=false;up();down(146,325);up();
  assert(ui.accessoryChoice()==4);
  wait();down(145,324);down(145,433);up();
  assert(ui.accessoryChoice()==4 && !label("确认重启"));
  wait();for(int i=0;i<90;i++) down(145,324); up();
  assert(ui.accessoryChoice()==5);
  // A suppressed press must not turn into a new touch when held.
  for(int i=0;i<45;i++) down(145,324);
  up();assert(ui.accessoryChoice()==5);
  tap(140,324);assert(ui.accessoryChoice()==6);
  for (int gap:{10,20,30,50,80,120,150,180}) {
    wait();
    auto before=ui.accessoryChanges();
    down(161,325);up(gap/10);down(158,327);up();
    assert(ui.accessoryChanges()==before+1);
  }
  wait();auto before=ui.accessoryChanges();
  for(int i=0;i<5;i++) { down(163,329);up(23); }
  assert(ui.accessoryChanges()==before+5);
  tap(252,330);assert(ui.accessoryChoice()==7);
  state.weekday=7;ui.applyState(state);tap(269,330);
  assert(ui.accessoryChoice()==0 && ui.accessoryIndex()==0);
  state.weekday=1;ui.applyState(state);assert(ui.accessoryChoice()==0);
  puts("PASS: all 7 styles, real toggle, date, same/different rapid taps, held echo, lift, I2C failure, multi-touch, wake and vertical drag");
}
static void settings() {
  page(7);
  split(261,392);assert(ui.dark() && ui.themeMode()==2);
  split(176,392);assert(!ui.dark() && ui.themeMode()==1);
  split(108,392);assert(ui.themeMode()==0);
  wait();down(276,270);down(202,270);up(2);down(107,270);down(41,270);up();
  assert(ui.brightness()>=10 && ui.brightness()<16 && ui.currentPage()==7);
  tap(272,270); assert(ui.brightness()>90);
  split(235,442); assert(!restarts && label("确认重启"));
  // Starting the confirm touch too early and holding must never bypass it.
  down(185,442); for(int i=0;i<55;i++) down(185,442); up();
  assert(!restarts);tap(79,441);assert(!label("确认重启"));
  tap(77,440); wait(5010); tap(240,440);assert(!restarts);
  split(244,52);assert(ui.infoOpen());assert(!ui.fullRefresh());
  split(157,425);assert(ui.fullRefresh() && ui.infoOpen());
  split(168,425);assert(!ui.fullRefresh() && ui.infoOpen());
  split(162,164);assert(!ui.infoOpen() && !label("确认重启") && !ui.volumeOpen());
  tap(122,442);wait(520);tap(244,440);assert(restarts==1 && label("设备忙"));
  restartOk=true;split(232,438);assert(restarts==2);
  tap(88,440);
  const auto before=ui.accessoryChoice();
  swipe(175,10,331);assert(ui.currentPage()==7 && ui.accessoryChoice()==before);
  swipe(35,280,236);assert(ui.currentPage()==7);
  puts("PASS: brightness drag, all themes, diagnostics and refresh, modal isolation, guarded restart cancel/timeout/busy/confirm, swipes on controls");
}

static void volume() {
  split(95,170); assert(ui.volumeOpen() && ui.playbackVolume()==70);
  auto target=ui.sideTarget(); assert(!target.matches(ui.sideTarget()));
  ui.sideClick();ui.sideHold();assert(ui.volumeOpen() && ui.currentPage()==7 && !ui.dark());
  split(266,279); assert(ui.playbackVolume()==75);
  split(53,279); assert(ui.playbackVolume()==70);
  split(249,51); assert(ui.playbackVolume()==0);
  tap(155,278); assert(!previews);
  split(249,51); split(162,280); assert(previews==1);
  ui.setPlaying(false);
  wait();down(140,204);down(194,204);up(2);down(244,204);up();
  assert(ui.playbackVolume()>80 && ui.playbackVolume()<=100 && ui.currentPage()==7);
  split(89,403);assert(!ui.volumeOpen() && !saves && ui.volume()==70);
  split(276,17); split(264,273); split(230,401);
  assert(ui.volume()==75 && saves==1 && !ui.volumeOpen());
  state.muted=true;ui.applyState(state); tap(266,17); assert(!ui.playbackVolume() && label("Unmute"));
  tap(234,412); assert(ui.volume()==75 && !ui.takeMuteToggle() && saves==1);
  tap(270,17);tap(253,54);tap(83,410);assert(!ui.takeMuteToggle());
  tap(270,17);tap(253,54);split(233,409);assert(ui.takeMuteToggle() && !ui.takeMuteToggle());
  state.muted=false;ui.applyState(state);
  puts("PASS: top and settings volume, +/-5, mute, disabled Test, preview, slider, Save, Cancel, side mute and modal isolation");
}
static void focusAndHome() {
  page(5);
  split(55,104);assert(ui.workday().active());
  split(110,171);assert(ui.timerRunning());wait(1500);
  split(110,171);assert(!ui.timerRunning());auto left=ui.remaining();wait(1600);assert(ui.remaining()==left);
  split(110,171);assert(ui.timerRunning());split(208,172);assert(!ui.timerRunning() && ui.remaining()==1500000);
  split(68,299);split(252,299);assert(ui.waterCount()==1 && label("1 次"));
  split(71,355);assert(ui.takeMuteToggle() && !ui.takeMuteToggle());
  split(234,355);assert(!ui.ledEnabled());split(233,355);assert(ui.ledEnabled());
  split(96,420);assert(!ui.motionEnabled());split(96,420);assert(ui.motionEnabled());
  split(229,420);assert(ui.dark());split(229,420);assert(!ui.dark());
  ui.sideHold();assert(ui.timerRunning());ui.sideHold();assert(!ui.timerRunning());
  page(0);
  state.task_count=2;
  ui.applyState(state);
  auto style=ui.accessoryIndex();
  split(48,54);assert(ui.accessoryChoice()==(style+1)%7);
  split(153,94);assert(ui.pets()==1);
  split(86,202);wait();assert(ui.currentPage()==1);page(0);
  split(86,266);assert(ui.currentPage()==2);page(0);
  split(86,325);assert(ui.currentPage()==2);page(0);
  split(85,393);assert(ui.currentPage()==3);page(0);
  ui.showBurnToast(5.5);assert(ui.burnVisible());split(154,247);assert(!ui.burnVisible() && ui.currentPage()==0);
  auto pending=ui.sideTarget();
  state.alert_id=11;ui.applyState(state);assert(!pending.matches(ui.sideTarget()));
  wait();down(110,19);state.alert_id=12;ui.applyState(state);up();
  assert(!ui.takeAck() && ui.activeAlert()==12);
  split(96,18);assert(ui.takeAck()==12 && ui.currentPage()==2);
  state.alert_id=13;state.alert_page=4;ui.applyState(state);split(91,19);
  wait(350);assert(ui.takeAck()==13 && ui.currentPage()==3);
  // The wall clock now controls work windows. Enter a real afternoon session.
  state.alert_id=0;strcpy(state.time_str,"13:30");ui.applyState(state);page(0);
  wait(90*60000);strcpy(state.time_str,"15:00");ui.applyState(state);
  // Only the first due reminder can be consumed by a split press.
  split(148,156);assert(ui.waterCount()==2 && label("已起身活动"));
  assert(!ui.sideClick() && label("2 次") && ui.currentPage()==0);
  wait(21*60000);strcpy(state.time_str,"15:21");ui.applyState(state);
  page(5);tap(107,172);page(0);wait(24*60000+5000);
  strcpy(state.time_str,"15:45");ui.applyState(state);
  assert(ui.timerRunning() && ui.remaining()<60000);
  down(153,155);
  lv_tick_inc(61000);ui.tick(lv_tick_get());up();
  assert(!ui.timerRunning() && ui.remaining()==0 && ui.waterCount()==2);
  wait(3000);split(151,154);assert(ui.remaining()==1500000 && ui.waterCount()==2);
  puts("PASS: focus start/pause/resume/reset, both counters, four switches, side hold, home shortcuts, face, reminders, burn and changing notices");
}
static void toyAndPages() {
  page(0);
  for(unsigned i=1;i<7;i++) {
    swipe(263,39,142);
    assert(ui.currentPage()==i);
  }
  for (int j=0;j<3;j++) {
    split(58+100*j,93);
    assert(ui.currentPage()==6);
  }
  auto* stage=lv_obj_get_child(lv_tileview_get_tile_active(lv_obj_get_child(lv_screen_active(),1)),-1);
  auto* sprite=lv_obj_get_child_by_type(stage,0,&lv_image_class);
  auto* next=lv_obj_get_child_by_type(stage,1,&lv_image_class);
  split(160,360);assert(lv_obj_get_y(sprite)>180 && lv_obj_get_y(next)<180);
  wait();down(247,228);for(int j=0;j<50;j++)down(247,228);
  down(87,226);up();assert(ui.currentPage()==6 && !ui.scrolling());
  ui.sideHold();assert(ui.currentPage()==6);
  swipe(260,42,250);assert(ui.currentPage()==0);
  page(6);
  for (int j=5;j>=-1;j--) {
    swipe(42,270,141);
    assert(ui.currentPage()==(j<0?6:j));
  }
  puts("PASS: seven pages in both directions, toy tabs, one drop, long drag, side hold and wrap");
}
static void keySequence() {
  wait();
  for (int x:{42,42,67,67,42,42,67,67}) {
    down(x,260); down(x,260); up(7);
  }
}
static void manualUI() {
  Workday::Record fresh;assert(ui.restoreDay(fresh));
  strcpy(state.date_str,"2027-01-02");state.weekday=5;state.mood=PetMood::CODING;
  auto clock=[](const char* time){strcpy(state.time_str,time);ui.applyState(state);lv_refr_now(nullptr);};
  page(5);clock("10:15");assert(ui.workday().phase()==Workday::Ready);
  shot(".pio/ready.rgb");
  tap(267,54);assert(ui.planOpen());shot(".pio/manual.rgb");
  tap(224,75);shot(".pio/prefs-man.rgb");
  auto real=ui.workday().record();
  split(166,125);assert(ui.tryingPlan() && ui.trialTime()==600);
  ui.advancePreview();assert(!ui.previewDay() && label("到工位 · 点开始上班"));
  split(154,376);assert(ui.trialTime()==600 && label("工作中"));
  tap(143,376);assert(ui.trialTime()==645);shot(".pio/example.rgb");
  tap(78,247);tap(133,376);assert(ui.trialTime()==690 && label("该喝水和起身了"));
  tap(228,321);tap(119,375);assert(ui.trialTime()==720);tap(230,320);
  tap(251,383);assert(label("已下班 · 停止提醒"));
  assert(!memcmp(&real,&ui.workday().record(),sizeof(real)));
  tap(270,24);tap(122,445);assert(!ui.modal());
  ui.previewPlan(true);assert(ui.previewDay());ui.advancePreview("later");ui.advancePreview();
  ui.advancePreview();assert(ui.previewDay()->due(0));ui.advancePreview("later");ui.advancePreview();
  assert(ui.trialTime()==655);ui.advancePreview("drink");ui.advancePreview("pause");
  assert(ui.previewDay()->phase()==Workday::Meeting);ui.advancePreview("pause");ui.advancePreview("end");
  assert(ui.previewDay()->phase()==Workday::Stopped);ui.previewPlan(false);
  assert(!ui.previewDay() && !memcmp(&real,&ui.workday().record(),sizeof(real)));
  split(54,105);assert(ui.workday().active() && ui.workday().next(0)==660 && ui.workday().next(1)==705);
  shot(".pio/started.rgb");
  page(0);clock("11:00");shot(".pio/home-water.rgb");
  split(233,156);assert(ui.workday().next(0)==670 && !ui.waterCount());
  clock("11:10");tap(125,154);assert(ui.waterCount()==1 && ui.workday().next(1)==705);
  page(5);clock("11:45");shot(".pio/stand-man.rgb");
  split(237,262);assert(ui.workday().next(1)==715);
  clock("11:55");tap(221,300);tap(80,300);assert(ui.waterCount()==2 && ui.workday().count(1)==1);
  clock("12:15");split(265,104);assert(ui.workday().phase()==Workday::Meeting);
  clock("13:15");assert(!ui.workday().due(0));shot(".pio/pause-man.rgb");
  clock("13:40");split(257,105);assert(ui.workday().next(0)==865 && ui.workday().next(1)==910);
  for(const char* t:{"14:25","15:10","15:55","16:40","17:25","18:10"}) {
    clock(t);assert(ui.workday().due(0));tap(85,300);
    if(ui.workday().due(1)) tap(230,300);
  }
  assert(ui.waterCount()==8 && ui.workday().count(1)==4);
  clock("19:25");split(64,108);assert(ui.workday().phase()==Workday::Stopped);
  assert(ui.waterCount()==8 && !ui.workday().due(0));shot(".pio/end-man.rgb");
  split(63,105);assert(ui.workday().active() && ui.waterCount()==8);
  split(63,105);clock("20:59");assert(!ui.workday().active());
  // Changing either interval in the editor must not clock in.
  tap(259,51);tap(226,77);tap(281,174);tap(165,438);
  assert(ui.workday().plan().interval[0]==50 && ui.workday().phase()==Workday::Stopped);
  puts("PASS: manual weekend shift, trial isolation, start, delayed action, dual due, unlimited pause, resume, stop and restart same day");
}

static void workdayUI() {
  Workday::Record scheduled;
  scheduled.plan.manual=0;scheduled.plan.interval[1]=60;
  assert(ui.restoreDay(scheduled));
  strcpy(state.date_str,"2026-12-30");state.weekday=2;state.mood=PetMood::CODING;
  auto clock=[](const char* time) {
    strcpy(state.time_str,time);
    ui.applyState(state);lv_refr_now(nullptr);
  };
  clock("09:50");page(5);clock("10:00");assert(!ui.waterCount());
  shot(".pio/work.rgb");
  split(265,52);assert(ui.planOpen() && label("工作时段"));
  shot(".pio/schedule.rgb");
  split(285,172);tap(150,177); // both time controls, back to default
  tap(286,124);tap(237,76);assert(label("喝水间隔"));shot(".pio/preferences.rgb");
  const auto base=ui.workday().record();
  split(173,322);assert(ui.tryingPlan() && ui.trialTime()==600);
  split(131,381);assert(ui.trialTime()==645 && label("该喝口水了"));
  shot(".pio/trial.rgb");
  split(82,322);tap(172,375);assert(ui.trialTime()==655);
  tap(82,252);tap(161,376);assert(ui.trialTime()==660);
  tap(235,324);assert(label("会议中 · 暂停提醒"));tap(168,371);
  assert(ui.trialTime()==690 && label("该起身活动了"));tap(233,248);tap(161,378);
  assert(ui.trialTime()==700);tap(85,254);tap(167,381);assert(ui.trialTime()==720);
  assert(label("午休 · 暂停提醒"));tap(159,380);assert(ui.trialTime()==810);
  for(int n=0;n<7 && ui.trialTime()<1140;n++)tap(159,386);
  assert(ui.trialTime()==1140 && label("已下班 · 停止提醒"));
  tap(162,379);assert(label("工作中"));
  tap(62,436);assert(ui.trialTime()==600);split(263,26);
  assert(!ui.tryingPlan() && ui.planOpen() && !memcmp(&base,&ui.workday().record(),sizeof(base)));
  tap(274,27); assert(!ui.planOpen() && ui.workday().plan().days==31);
  ui.previewPlan(true);wait();assert(ui.tryingPlan());ui.advancePreview();
  assert(ui.trialTime()==645);ui.previewPlan(false);assert(!ui.modal());
  assert(!memcmp(&base,&ui.workday().record(),sizeof(base)));
  tap(263,55);tap(222,72);tap(283,221);tap(132,220);tap(132,271);tap(135,367);
  tap(168,441);assert(!ui.modal() && ui.workday().plan().goal==7 && ui.workday().plan().sound);
  ui.planSaved(true);
  assert(!ui.workday().dirty());page(0);clock("10:45");
  assert(ui.takeHealthTone() && !ui.takeHealthTone());shot(".pio/due.rgb");
  split(237,154);assert(!ui.waterCount() && ui.workday().next(0)==655);
  page(2);clock("10:55");assert(ui.takeHealthTone());
  state.alert_id=91;ui.applyState(state);assert(ui.activeAlert()==91 && !ui.takeHealthTone());
  state.alert_id=0;ui.applyState(state);wait();tap(164,19);wait();assert(ui.currentPage()==5);
  split(67,299);assert(ui.waterCount()==1 && ui.workday().next(0)==700);
  clock("11:00");assert(ui.workday().due(1));
  shot(".pio/stand.rgb");
  split(59,105);assert(ui.workday().phase()==Workday::Meeting && !ui.workday().due(1));
  shot(".pio/meeting.rgb");
  clock("11:30");split(236,300);assert(ui.workday().count(1)==1);
  clock("12:10");assert(ui.workday().phase()==Workday::Lunch);shot(".pio/lunch.rgb");
  clock("13:30");assert(ui.workday().next(0)==855);
  split(254,52);tap(245,77);tap(228,125);assert(ui.workday().close()==1200);
  tap(265,55);tap(236,74);tap(84,129);assert(ui.workday().phase()==Workday::Stopped);
  clock("18:30");assert(!ui.workday().due(0) && !ui.workday().due(1));
  puts("PASS: physical hit targets, both tabs, test run isolation, cancel, save, chime, activity while coding, alert priority, meeting, lunch, snooze, overtime, finish");
}

static void networks() {
  page(7);
  split(99,114);assert(scans==1 && ui.wifiOpen());
  ui.networkResult(nullptr,0,true,false);assert(label("扫描失败，请重试"));
  split(153,440);assert(scans==2);
  for(int j=0;j<14;j++) {
    char ssid[16];snprintf(ssid,sizeof ssid,"Test%d",j);
    ui.networkResult(ssid,-66,false,true);ui.networkResult(ssid,-60,false,true);
  }
  ui.networkResult(nullptr,0,true,true);
  split(259,442);assert(label("Test6") && !label("Test12"));
  split(45,444);assert(label("Test0"));
  for(int i=0;i<6;i++) {
    split(83,109+i*54);assert(ui.keyboardOpen());
    split(270,30);assert(!ui.keyboardOpen() && ui.wifiOpen());
  }
  tap(79,112);split(21,447);assert(ui.wifiOpen() && !ui.keyboardOpen());
  split(260,26);assert(!ui.wifiOpen() && !ui.volumeOpen());
  tap(97,122);ui.networkResult("Test6",-73,false,true);
  ui.networkResult(nullptr,0,true,true);tap(80,112);
  tap(146,181);assert(!joins && label("密码长度需为 8 至 63 字节"));
  // Uppercase and symbols, space, cursor movement and backspace must also
  // work. Type an edited prefix and clear it before testing repeated letters.
  auto* panel=lv_obj_get_child(lv_screen_active(),-1);
  auto* field=lv_obj_get_child_by_type(panel,0,&lv_textarea_class);
  assert(field);
  tap(18,325);tap(42,262);tap(18,325);
  assert(!strcmp(lv_textarea_get_text(field),"Q"));
  tap(160,447);tap(68,447);tap(296,262);
  assert(!strcmp(lv_textarea_get_text(field)," "));
  tap(250,447);tap(296,262);assert(!strlen(lv_textarea_get_text(field)));
  tap(13,264);tap(47,260);assert(!strcmp(lv_textarea_get_text(field),"2"));
  tap(294,259);assert(!strlen(lv_textarea_get_text(field)));
  tap(267,30);tap(82,112);
  keySequence();tap(293,324);assert(joins==1 && ui.keyboardOpen());
  keySequence();tap(292,447);assert(joins==2 && ui.keyboardOpen());
  joinOk=true;
  keySequence();split(156,185);
  assert(joins==3 && ui.wifiOpen() && !ui.keyboardOpen());
  puts("PASS: mock Wi-Fi scan/retry/pagination, 6 rows, Back, cancel, rapid repeated characters, length validation, Return/checkmark/Connect and busy state");
}
int main() {
  setbuf(stdout,nullptr);
  setup();controllerFrames();accessories();settings();volume();focusAndHome();toyAndPages();manualUI();workdayUI();networks();
  return 0;
}
