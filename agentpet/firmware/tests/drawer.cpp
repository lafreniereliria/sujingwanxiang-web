// Exercise real pointer events, including the page underneath the drawer.
#define main runTouchSuite
#include "touch.cpp"
#undef main
static void pull(int x,int y,int dy,int dx=0,int steps=8) {
  wait();
  for(int i=0;i<=steps;i++)down(x+dx*i/steps,y+dy*i/steps);
  up();
  for(int i=0;i<12;i++)wait(20);
}
static void aligned(unsigned p) {
  auto* view=lv_obj_get_child(lv_screen_active(),1);
  assert(!ui.scrolling() && ui.currentPage()==p && !ui.modal());
  assert(lv_tileview_get_tile_active(view)==lv_obj_get_child(view,p));
  assert(lv_obj_get_scroll_x(view)==int(p*320));
}
static void opened(unsigned from) {
  assert(ui.currentPage()==7 && !ui.modal() && !ui.scrolling());
  assert(label("系统设置") && lv_obj_get_scroll_x(lv_obj_get_child(lv_screen_active(),1))==int(from*320));
}
int main(){
  setbuf(stdout,nullptr);setup();
  page(0);
  unsigned pets=ui.pets(), drops=ui.toyView().drops, changes=ui.pageChanges(), swipes=ui.swipeCount();
  for(int i=0;i<7;i++){
    page(i);
    unsigned n=ui.pageChanges();
    pull(160,8,140);opened(i);
    pull(160,471,-170);aligned(i);
    pull(269,18,97,-12,1);opened(i);
    pull(103,318,-142);aligned(i);
    pull(106,50,125,28);opened(i);
    tap(160,471);wait();aligned(i);
    assert(ui.pageChanges()==n+6 && ui.settingsPulls()==unsigned(3*i+3));
  }
  assert(ui.pageChanges()==changes+48 && ui.swipeCount()==swipes);
  assert(ui.pets()==pets && ui.toyView().drops==drops && !saves && !previews && !restarts);
  puts("PASS: 21 pull downs, 7 pages, header/speaker/content, up or handle returns to exact page, no tap or drop");
  page(2);pull(140,14,38);aligned(2);
  pull(170,108,123);aligned(2);
  pull(108,18,61,150);aligned(2);
  wait();down(160,10);down(160,240);down(160,18);up();wait();aligned(2);
  down(160,12);down(160,180);step(TouchFilter::Multi);up();wait();aligned(2);
  pull(110,48,152,70,1);opened(2);ui.sideClick();wait();aligned(2);
  state.alert_id=991;state.alert_page=3;strcpy(state.alert_tool,"Test");ui.applyState(state);
  pull(66,14,143);opened(2);assert(ui.activeAlert()==991 && !ui.takeAck());
  state.alert_id=0;ui.applyState(state);pull(80,355,-169);aligned(2);
  puts("PASS: short, cancelled, interrupted, diagonal, side return and notification isolation");
  // Reversing a vertical stroke at the same finger position must not be
  // mistaken for a repeated tap, even before the opening animation ends.
  wait();down(143,12);down(143,145);up();
  assert(ui.currentPage()==7);
  down(145,145);down(145,41);up();wait();aligned(2);
  assert(!ui.wifiOpen());
  puts("PASS: fast same-point reversal before first drawer animation tick");
  page(4);pull(144,12,188);opened(4);
  shot(".pio/pull-light.rgb");
  assert(ui.volume()==70);
  wait();down(209,195);down(282,195);down(234,195);
  printf("live gain %u writes %d\n",ui.volume(),saves);
  assert(ui.playbackVolume()>=78 && ui.playbackVolume()<=82 && !saves);
  up();wait();opened(4);
  assert(saves==1 && !previews && ui.volume()>=78 && ui.volume()<=82);
  auto saved=ui.volume();
  down(84,195);step(TouchFilter::Multi);up();wait();
  assert(ui.volume()==saved && saves==1);
  pull(174,195,-145);
  assert(ui.volume()==saved && saves==1);opened(4);
  failSave=true;tap(84,195);assert(ui.volume()==saved && saves==2);
  failSave=false;wait(3000);
  tap(35,195);printf("minimum=%d, saves=%d\n",ui.volume(),saves);assert(ui.volume()==0 && ui.quiet() && saves==3);
  tap(284,195);assert(ui.volume()==100 && saves==4);
  tap(209,195);assert(ui.volume()>=69 && ui.volume()<=71 && saves==5);
  tap(80,170);assert(ui.volumeOpen() && ui.playbackVolume()==ui.volume());
  pull(143,15,140);assert(ui.volumeOpen());
  tap(240,275);tap(225,409);assert(ui.volume()>=74 && ui.volume()<=76);
  assert(!ui.volumeOpen());opened(4);
  state.muted=true;ui.applyState(state);
  tap(160,195);assert(ui.volume()>=49 && ui.volume()<=51 && !ui.takeMuteToggle() && ui.quiet());
  state.muted=false;ui.applyState(state);
  assert(!ui.quiet() && !previews && !restarts);
  ui.setDarkTheme(true);wait();shot(".pio/pull-dark.rgb");
  puts("PASS: live gain, one save per drag, cancel, errors, bounds, advanced panel and mute preservation");
  tap(75,125);assert(ui.wifiOpen());
  pull(107,20,145);pull(71,391,-112);assert(ui.wifiOpen());
  tap(265,24);opened(4);pull(150,471,-174);aligned(4);
  strcpy(state.time_str,"23:52");ui.applyState(state);wait(61000);
  assert(ui.night() && ui.quiet());
  pull(92,12,86);opened(4);pull(43,385,-144);aligned(4);
  puts("PASS: Wi-Fi modal isolation and night-time first interaction");
}
