#!/usr/bin/env python3
"""Run from firmware via python3 tests/check_gravity.py; no serial or board I/O."""
from pathlib import Path
import os
import subprocess
import sys
if not Path(".pio/host-lvgl.a").is_file():
    subprocess.run([sys.executable, "../tools/test_ui.py", "--library"], check=True)
import tempfile

# Fixed signed QMI8658 high bytes (1/64 g). Flat, right and bottom are
# measurements. Left/top are reflected about the measured rest pose, not
# computed from Gravity::fromSensor. Neither reflection is a physical test.
axes = {
    "left": (-4,-37,-59),
    "right": (-4,29,-59),
    "up": (16,-6,-65),
    "down": (-24,-2,-65),
    "flat": (-4,-4,-68),
}
touch = Path("tests/touch.cpp").read_text().split("static void controllerFrames()")[0]
main = Path("src/main.cpp").read_text()
bus = Path("src/sensor_bus.h").read_text()
code = touch + r"""
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <string>
#include "imu_gesture.h"
#if __has_include("toy_gravity.h")
#include "toy_gravity.h"
#endif
namespace SensorBus {
""" + bus[bus.index("enum Mode"):bus.index("struct Battery")] + r"""
std::atomic<Mode> requested{Off};
std::deque<Tilt> tilts;
}
static uint32_t millis(){return lv_tick_get();}
namespace Speaker { bool streaming(){ return false; } }
constexpr bool pdTRUE=true;
static bool xQueueReceive(std::deque<SensorBus::Tilt>& q, SensorBus::Tilt* p, int){
    if(q.empty()) return false;
    *p=q.front(); q.pop_front(); return true;
}
auto& g_ui=ui;
uint32_t lastInteraction=0;
""" + main[main.index("static bool imu_valid="):main.index("static void lv_touch_read_cb(")] + r"""
struct Axes { int16_t x,y,z; };
struct Center { double x,y; };
constexpr int iconCount=9, iconSize=40;
static lv_obj_t *stage;
static int errors;
static const char *readout(){
    return lv_label_get_text(lv_obj_get_child_by_type(stage,0,&lv_label_class));
}
static void check(bool ok,const char* msg){
    if(ok) return;
    ++errors;
    fprintf(stderr,"FAIL @%ums: %s [%s]\n",millis(),msg,readout());
}
// Read the displayed LVGL image positions, never the physics state itself.
static Center center(){
    lv_obj_update_layout(stage);
    assert(lv_obj_get_child_count_by_type(stage,&lv_image_class)==iconCount);
    double x=0,y=0;
    for(int i=0;i<iconCount;i++){
        auto* icon=lv_obj_get_child_by_type(stage,i,&lv_image_class);
        assert(icon && !lv_obj_has_flag(icon,LV_OBJ_FLAG_HIDDEN));
        assert(lv_obj_get_width(icon)==iconSize && lv_obj_get_height(icon)==iconSize);
        x+=lv_obj_get_x(icon)+lv_obj_get_width(icon)*.5;
        y+=lv_obj_get_y(icon)+lv_obj_get_height(icon)*.5;
    }
    return {x/iconCount,y/iconCount};
}
enum Data { Fresh, Invalid, Empty, FromHome, Old };
static void cycle(Axes raw,Data kind,int finger=-1){
    using namespace SensorBus;
    lv_tick_inc(10);
    if(kind!=Empty){
        const bool valid=kind!=Invalid;
        Tilt packet{millis()-(kind==Old?450U:0U),{raw.x,raw.y,raw.z},
                    kind==FromHome?Home:Toy,valid};
        tilts.clear();tilts.push_back(packet);
    }
    pollTilt(millis());
    assert(requested.load()==Toy && ui.currentPage()==6 && !ui.scrolling());
    sample=finger<0 ? TouchFilter::Up:TouchFilter::Down;
    px=finger; py=228;
    lv_indev_read(input);
    ui.tick(millis());
    lv_refr_now(nullptr);
}
static void hold(Axes a,int ms,int finger=-1,Data kind=Fresh){
    for(int i=0;i<ms;i+=10) cycle(a,(i%30==0)?kind:Empty,finger);
}
static Center settle(const char* edge,Axes a,int dx,int dy){
    const auto first=center();
    hold(a,450);
    const auto mid=center();
    hold(a,1650);
    const auto last=center();
    printf("%-6s %d-icon centroid (%.1f,%.1f) -> 450ms (%.1f,%.1f) -> 2100ms (%.1f,%.1f) [%s]\n",
           edge,iconCount,first.x,first.y,mid.x,mid.y,last.x,last.y,readout());
    const double travel=dx*(last.x-first.x)+dy*(last.y-first.y);
    const double orthogonal=fabs(dy*(last.x-first.x)-dx*(last.y-first.y));
    check(travel>35 && travel>orthogonal && dx*(last.x-146)+dy*(last.y-151)>35,edge);
    check(strstr(readout(),"触控")==nullptr,"valid sample switched to touch");
    return last;
}
static void outage(Axes upper,Axes lower){
    hold(upper,300);
    const auto initial=center();
    bool flicker=false;
    for(int i=1;i<=9;i++){
        cycle(lower,i==1||i==4 ? Invalid : i==7 ? Old:Empty);
        flicker|=strstr(readout(),"触控")!=nullptr;
    }
    check(!flicker,"brief invalid/stale packets switched to touch");
    check(center().y-initial.y<8,"brief loss forced the icons downward");
    hold(upper,240);
    hold(lower,420,-1,Invalid);
    check(strstr(readout(),"触控")!=nullptr,"persistent failure never fell back");
    hold(upper,240);
    check(strstr(readout(),"触控")==nullptr,"valid input did not recover");
    hold(lower,420,-1,Empty);
    check(strstr(readout(),"触控")!=nullptr,"missing stream never fell back");
    hold(upper,180);
    check(strstr(readout(),"触控")==nullptr,"no recovery after empty stream");
    printf("packet gap 90ms, continuous errors/empty queue 420ms, resumed [%s]\n",readout());
}
static void drag(Axes left){
    hold(left,1600);
    const auto before=center();
    const auto released=filter.releases;
    hold(left,600,160); // physical long press through the production touch filter
    hold(left,1700,271);
    const auto held=center();
    check(filter.busy() && held.x>before.x+75,"drag never took over gravity");
    hold(left,180);
    check(!filter.busy() && filter.releases==released+1,"release did not reach LVGL");
    check(strstr(readout(),"触控")==nullptr,"finger still overrode tilt 180ms after lift");
    hold(left,330);
    const auto after=center();
    check(after.x<held.x-12,"no leftward motion 510ms after rightward drag release");
    printf("long drag: x %.1f -> %.1f, 510ms after release %.1f [%s]\n",
           before.x,held.x,after.x,readout());
}
int main(int argc,char** argv){
    assert(argc==17);
    setbuf(stdout,nullptr);
    auto raw=[&](int pos){
        auto axis=[&](int idx){int v=atoi(argv[idx]);assert(v>=-128 && v<128);return int16_t(v*256);};
        return Axes{axis(pos),axis(pos+1),axis(pos+2)};
    };
    const auto left=raw(1),right=raw(4),upper=raw(7),lower=raw(10),flat=raw(13);
    setup(); sensorReady=true; page(6); pollTilt(millis());
    const int theme=atoi(argv[16]);
    for(int j=0;j<theme;j++) ui.sideHold();
    printf("Theme %d\n",theme+1);
    stage=lv_obj_get_child(lv_tileview_get_tile_active(lv_obj_get_child(lv_screen_active(),1)),-1);
    assert(stage);
    settle("left",left,-1,0);
    settle("right",right,1,0);
    settle("down",lower,0,1);
    settle("up",upper,0,-1);
    outage(upper,lower);
    drag(left);
    page(0);pollTilt(millis());page(6);pollTilt(millis());
    hold(right,210,-1,FromHome);
    check(strstr(readout(),"触控")!=nullptr,"wrong-page samples activated the game");
    hold(right,1200);
    check(center().x>175 && strstr(readout(),"触控")==nullptr,"page re-entry ignored current data");
    // Reset the sprite field only after giving the IMU time to settle, so
    // residual momentum from the previous direction does not mask flat bias.
    hold(flat,600);
    ui.sideHold();
    lv_refr_now(nullptr);
    const auto before=center();
    hold(flat,1350);
    const auto neutral=center();
    printf("flat %d-icon centroid (%.1f,%.1f) -> (%.1f,%.1f) [%s]\n",
           iconCount,before.x,before.y,neutral.x,neutral.y,readout());
    check(fabs(neutral.x-before.x)<25 && fabs(neutral.y-before.y)<60,
          "flat input generated sustained gravity");
    // A residual -3/-3 counts from the measured flat trim used to
    // produce -1/-1 counts of force for tens of seconds after set-down.
    Axes nearLevel{int16_t(-1*256),int16_t(-7*256),int16_t(-68*256)};
    hold(nearLevel,3300);
    const auto stopped=center();
    check(fabs(neutral.x-stopped.x)<2 && fabs(neutral.y-stopped.y)<2,
          "slight rest tilt produced sustained drift");
    hold(Axes{int16_t(-4*256),int16_t(2*256),int16_t(-68*256)},1500);
    check(center().x>stopped.x+24,"deliberate slight tilt must still move the discs");
    check(shakeChanges==0,"game motion triggered a home shake");
    if(errors) return 1;
    puts("PASS production pollTilt -> LVGL, four directions, packet loss/recovery, long drag/release and page re-entry");
}
"""
target = Path(".pio/gravity_path.cpp")
target.write_text(code)
with tempfile.TemporaryDirectory(prefix="gravity_path_",dir=Path.cwd()/".pio") as td:
    env = dict(os.environ, TMPDIR=td, TMP=td, TEMP=td, CLANG_MODULE_CACHE_PATH=td)
    exe = ".pio/gravity_path_test"
    subprocess.run(["clang++","-O1","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    "-std=c++17","-DLV_CONF_INCLUDE_SIMPLE","-Iinclude","-Isrc",
                    "-I.pio/libdeps/waveshare_esp32s3_35b/lvgl",
                    *map(str,sorted(Path("src").glob("ui_*.cpp"))),str(target),
                    ".pio/host-lvgl.a","-o",exe],
                   env=env,check=True)
    if "--build-only" not in sys.argv:
        assert all(axes.values()), "Waiting for board measurements"
        inputs = [str(v) for vec in axes.values() for v in vec]
        for theme in range(3):
            subprocess.run([exe,*inputs,str(theme)],check=True,env=env,timeout=45)
