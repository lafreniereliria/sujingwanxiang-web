"""From firmware/ run python3 tests/check_queue.py against the host LVGL and fonts libraries."""
from pathlib import Path
import subprocess
import sys
if not Path(".pio/host-lvgl.a").is_file():
    subprocess.run([sys.executable, "../tools/test_ui.py", "--library"], check=True)
base=Path('tests/touch.cpp').read_text().split('static void controllerFrames()')[0]
src=Path('src/main.cpp').read_text()
bus=Path('src/sensor_bus.h').read_text()
code=base+r'''
#include <deque>
namespace SensorBus {
''' +bus[bus.index('struct Packet'):bus.index('struct Tilt')]+r'''
std::deque<Packet> touches;
}
static uint32_t millis(){return lv_tick_get();}
namespace UiTiming {enum {Touch,Lvgl}; static void enter(int){}}
constexpr bool pdTRUE=true;
constexpr unsigned LCD_WIDTH=320,LCD_HEIGHT=480;
static bool xQueueReceive(std::deque<SensorBus::Packet>& q,SensorBus::Packet* p,int){
  if(q.empty()) return false;
  *p=q.front();q.pop_front();return true;
}
static size_t uxQueueMessagesWaiting(std::deque<SensorBus::Packet>& q){return q.size();}
auto& touch=filter;
auto& g_ui=ui;
bool sensorReady=true;
uint32_t lastInteraction=0;
''' +src[src.index('static void lv_touch_read_cb('):src.index('static void lv_flush_cb(')]+r'''
static void send(bool down, bool ok=true, int late=0,bool drain=true){
  SensorBus::Packet p{};
  lv_tick_inc(10);
  p.at=millis()-late;
  p.ok=ok;
  if(down){p.raw[1]=1;p.raw[2]=0x80;p.raw[3]=155;p.raw[4]=1;p.raw[5]=73;}
  SensorBus::touches.push_back(p);
  if(drain)lv_indev_read(input);
}
static void release(){for(int k=0;k<6;k++)send(false);}
// Controller and GUI run at different cadences. Hold the UI for part or
// all of a swipe (including release), then drain the real read callback.
static void queuedStroke(int x, int delta,int samples,int batch){
  for(int i=0;i<samples+6;i++){
    SensorBus::Packet p{};
    lv_tick_inc(10); p.at=millis(); p.ok=true;
    if(i<samples) {
      const int pos=x+i*delta/(samples-1);
      p.raw[1]=1; p.raw[2]=0x80|(pos>>8); p.raw[3]=pos&255; p.raw[5]=144;
      if(i==3 || i==4) memset(p.raw,0xff,sizeof(p.raw));
      if(i==7)p.ok=false;
    }
    SensorBus::touches.push_back(p);
    if((i+1)%batch==0 || i==samples+5)lv_indev_read(input);
  }
  assert(SensorBus::touches.empty() && !touch.busy() && !ui.scrolling());
}
int main(){
 setup();lv_indev_set_read_cb(input,lv_touch_read_cb);
 release();
 assert(ui.accessoryChoice()==7);
 send(true);assert(touch.busy());
 for(int n=0;n<215;n++){lv_tick_inc(10);lv_indev_read(input);}
 assert(!touch.busy()&&ui.accessoryChoice()==7);
 send(true);send(true);release();assert(ui.accessoryChoice()==7);
 wait();send(true,true,110);release();assert(ui.accessoryChoice()==7);
 wait();send(true);send(true,false);send(true);release();
 assert(!touch.busy() && ui.accessoryChoice()==2);
 wait();send(true,true,0,false);send(true,true,0,false);
 send(false,true,0,false);send(false,true,0,false);send(false,true,0,false);send(false);
 assert(SensorBus::touches.empty() && ui.accessoryChoice()==3);
 wait();send(true);lv_tick_inc(2036);send(false);release();assert(ui.accessoryChoice()==3);
 wait();send(true);release();assert(ui.accessoryChoice()==4);
 page(2);
 const unsigned before=ui.pageChanges(), count=ui.swipeCount();
 for(int batch:{1,5,8,10,13,17,21,24}){
    queuedStroke(210,-79,18,batch);
    assert(ui.currentPage()==3);
    queuedStroke(131,79,18,batch);
    assert(ui.currentPage()==2);
 }
 assert(ui.pageChanges()==before+16 && ui.swipeCount()==count+16);
 // Two complete strokes must not depend on an intervening animation tick.
 for(int dir:{-1,1})for(int i=0;i<12;i++){
   SensorBus::Packet p{};
   lv_tick_inc(10); p.at=millis(); p.ok=true;
   if(i<6){
      p.raw[1]=1; p.raw[2]=0x80;
      p.raw[3]=(dir<0 ? 214 : 134)+dir*i*16;
      p.raw[5]=144;
   }
   SensorBus::touches.push_back(p);
 }
 lv_indev_read(input);
 assert(ui.currentPage()==2 && !ui.scrolling() && !touch.busy());
 assert(ui.pageChanges()==before+18 && ui.swipeCount()==count+18);
 puts("PASS: complete outward and return strokes in one 24-frame read, no timer or display tick");
 puts("PASS: 16 bidirectional swipe bursts, 1-24 samples per batch, FF gaps, invalid frame, real LVGL queue drain");
 puts("PASS: production LVGL queue adapter, 2s sensor outage while pressed, held finger on recovery, stale reports, transient failure, queued tap, delayed release, clean next click");
}
'''
Path('.pio/queue.cpp').write_text(code)
subprocess.run(['clang++','-O1','-fsanitize=address,undefined','-std=c++17','-DLV_CONF_INCLUDE_SIMPLE','-Iinclude','-Isrc','-I.pio/libdeps/waveshare_esp32s3_35b/lvgl',*map(str,Path('src').glob('ui_*.cpp')),'.pio/queue.cpp','.pio/host-lvgl.a','-o','.pio/test_queue'],check=True)
subprocess.run(['.pio/test_queue'],check=True)
