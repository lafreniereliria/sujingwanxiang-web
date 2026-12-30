#define main runTouchSuite
#include "touch.cpp"
#undef main
static uint32_t persisted=0;
static int writes=0;
static bool store(uint32_t data) {
  ++writes;
  if(failSave) return false;
  persisted=data;
  return true;
}
static void checkFit(lv_obj_t* obj) {
  if(lv_obj_has_flag(obj,LV_OBJ_FLAG_HIDDEN)) return;
  if(lv_obj_check_type(obj,&lv_label_class)) {
    lv_area_t a,b;
    lv_obj_get_coords(obj,&a);
    lv_obj_get_coords(lv_obj_get_parent(obj),&b);
    if(a.x1<b.x1 || a.x2>b.x2 || a.y1<b.y1 || a.y2>b.y2){
      fprintf(stderr,"out of bounds: %s\n",lv_label_get_text(obj));
      assert(false);
    }
  }
  for(unsigned i=0;i<lv_obj_get_child_count(obj);++i)checkFit(lv_obj_get_child(obj,i));
}
static void fitPanel(){
  assert(ui.lightsOpen() && ui.modal() && ui.currentPage()==7);
  checkFit(lv_obj_get_child(lv_screen_active(),-1));
}
int main(){
  for(unsigned b=0;b<3;++b)for(unsigned n=0;n<=5;++n){
    unsigned lit=0;
    for(unsigned i=0;i<5;++i){
      const auto rgb=MeterLights::pixel(n,b,i);
      lit+=rgb!=0;
      if(rgb) assert(rgb!=MeterLights::pixel(n,(b+1)%3,i));
    }
    assert(lit==n && !MeterLights::pixel(n,b,5));
  }
  setup();ui.configureLights(0,store);ui.lightPower(true);
  assert(ui.allowLights(lv_tick_get()) && ui.savedLights().mode==LedFx::Auto);
  ui.networkStatus("Long Wi-Fi network name here","subnet",-52);wait();shot(".pio/lights-settings.rgb");
  tap(246,113);fitPanel();assert(!ui.sideClick());
  assert(label("跟随桌宠状态、任务提醒和音乐律动"));
  tap(253,30);assert(!ui.allowLights(lv_tick_get()));tap(253,30);
  for(int i=0;i<12;++i){
    tap(49+74*(i%4),141+44*(i/4));
    fitPanel();
    assert(label("慢")== (i>=2));
  }
  tap(259,319);tap(162,25);fitPanel();
  assert(label("灵敏度") && label("低") && label("高") && label("试律动 20 秒"));
  assert(!ui.meterRequested(lv_tick_get()));
  tap(142,445);assert(ui.meterRequested(lv_tick_get()));
  assert(ui.activeLights(lv_tick_get()).speed==1);
  tap(105,322);assert(ui.activeLights(lv_tick_get()).speed==0);
  tap(260,322);assert(ui.activeLights(lv_tick_get()).speed==2);
  tap(188,322);assert(ui.activeLights(lv_tick_get()).speed==1);
  ui.meterState(2,5,0);wait(120);fitPanel();shot(".pio/lights-mic.rgb");
  tap(142,445);assert(!ui.meterRequested(lv_tick_get()));
  ui.meterState(0,0,0);wait(120);
  tap(197,185);wait(120);assert(label("速度") && label("慢"));
  tap(142,445);assert(ui.activeLights(lv_tick_get()).speed==2);
  tap(142,445);wait(120);shot(".pio/lights-aurora.rgb");
  tap(123,185);shot(".pio/lights-rainbow.rgb");
  tap(270,140); tap(184,265);tap(261,314);fitPanel();
  assert(label("跑马灯  ·  薄荷绿  ·  屏幕预览"));
  wait();down(70,386);for(int i=1;i<=8;i++)down(70+25*i,387);up();
  assert(!writes && ui.modal());shot(".pio/lights-light.rgb");
  tap(51,444);assert(!ui.lightsOpen() && !writes && ui.savedLights().mode==LedFx::Auto);
  strcpy(state.time_str,"00:41");ui.applyState(state);wait();
  assert(!ui.allowLights(lv_tick_get()) && ui.night() && ui.dark());
  tap(242,116);tap(270,140);tap(184,261);tap(256,314);
  fitPanel();shot(".pio/lights-night.rgb");
  assert(!ui.allowLights(lv_tick_get()));
  tap(143,441);uint32_t t=lv_tick_get();
  assert(ui.allowLights(t) && ui.quiet() && ui.night() && ui.lightTest(t));
  assert(ui.activeLights(t).mode==LedFx::Chase && ui.activeLights(t).color==3);
  assert(ui.activeLights(t).speed==2 && ui.activeLights(t).brightness==5);
  shot(".pio/lights-test.rgb");
  wait(18500);tap(198,140);ui.applyState(state);
  assert(ui.activeLights(lv_tick_get()).mode==LedFx::Breathe);
  assert(ui.lightTest(t+19800));
  assert(!ui.lightTest(t+20000));
  wait(1300);assert(!ui.allowLights(lv_tick_get()) && !ui.lightTest(lv_tick_get()) && ui.night());
  tap(144,440);assert(ui.lightTest(lv_tick_get()));tap(144,440);
  assert(!ui.lightTest(lv_tick_get()) && !writes);
  tap(144,440);ui.lightPower(false);wait();assert(!ui.lightTest(lv_tick_get()));
  tap(144,440);assert(!ui.allowLights(lv_tick_get()));ui.lightPower(true);wait();
  assert(!ui.lightTest(lv_tick_get()));tap(144,440);
  tap(52,440);assert(!ui.lightTest(lv_tick_get()) && !ui.lightsOpen() && !writes);
  tap(248,109);tap(270,140);tap(183,265);tap(256,314);
  tap(286,386);tap(144,440);assert(ui.activeLights(lv_tick_get()).brightness==25);
  failSave=true;tap(265,440);assert(ui.lightsOpen() && writes==1 && !persisted && !ui.lightTest(lv_tick_get()));
  assert(label("保存失败，请重试"));
  failSave=false;tap(259,440);assert(writes==2 && !ui.modal() && persisted);
  uint32_t saved=persisted;
  ui.configureLights(saved,store);
  assert(ui.savedLights().mode==LedFx::Chase && ui.savedLights().brightness==25);
  assert(ui.savedLights().speed==2 && ui.savedLights().color==3);
  strcpy(state.time_str,"10:32");ui.applyState(state);wait();assert(ui.allowLights(lv_tick_get()));
  page(5);tap(235,354);assert(!ui.ledEnabled() && writes==3);
  page(7);tap(252,114);fitPanel();tap(261,33);tap(255,445);
  assert(ui.ledEnabled() && persisted==saved && writes==4);
  for(int i=0;i<8;++i){tap(234,119);fitPanel();tap(258,443);assert(!ui.lightsOpen() && writes==4);}
  tap(75,125);assert(ui.wifiOpen());tap(260,30);
  page(5);tap(240,55);assert(ui.planOpen());
  lv_mem_monitor_t mem{};lv_mem_monitor(&mem);
  printf("LVGL free after lighting, Wi-Fi and plan: %u, largest: %u\n",unsigned(mem.free_size),unsigned(mem.free_biggest_size));
  assert(mem.free_biggest_size>4096);
  tap(260,35);wait();
  page(7); tap(250,114); tap(160,25); tap(113,323); tap(45,386); tap(257,445); wait();
  ui.configureLights(persisted,store);assert(ui.savedLights().speed==0);
  assert(ui.savedLights().mode==LedFx::Mic && ui.meterRequested(lv_tick_get()));
  strcpy(state.time_str,"23:30");ui.applyState(state);wait();
  assert(!ui.meterRequested(lv_tick_get()));
  tap(250,114);wait(100);shot(".pio/lights-mic-night.rgb");
  tap(147,445);assert(ui.meterRequested(lv_tick_get()));
  ui.meterState(2,4,1);wait(100);shot(".pio/lights-mic-test.rgb");
  wait(20000);assert(!ui.meterRequested(lv_tick_get()) && !ui.allowLights(lv_tick_get()));
  ui.meterState(0,0,0);tap(147,445);assert(ui.meterRequested(lv_tick_get()));
  ui.lightPower(false);assert(!ui.meterRequested(lv_tick_get()));
  ui.lightPower(true);wait(); assert(!ui.meterRequested(lv_tick_get()));
  puts("PASS: modes, palette, pace, slider, screen and USB preview, night cutoff 20s, stop, loss, save failure, cancel and restore, quick toggle");
}
