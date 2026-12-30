// Desktop LVGL benchmark. From firmware/ with the same host libraries as check_gravity.py
//   for src in ../baseline/firmware .; do
//     clang++ -std=c++17 -O2 -DLV_CONF_INCLUDE_SIMPLE -I"$src/include" -I"$src/src" \
//       -I.pio/libdeps/waveshare_esp32s3_35b/lvgl "$src"/src/ui_*.cpp tests/toy_bench.cpp \
//       .pio/libpet_lvgl.dylib .pio/libpet_fonts.dylib -o .pio/toy_bench && .pio/toy_bench
//   done
// The baseline is the extracted 3.6.11 release. Timing uses simulated LVGL
// ticks. The panel transfer and SPI latency are NOT part of this desktop run.
#include "ui_manager.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {
constexpr int width=320, height=480, period=7200, quietMs=3000;
constexpr double tau=6.283185307179586;
alignas(16) uint16_t screen[height][width], panel[height][width], reference[height][width];
PetUiManager ui;
lv_obj_t* stage;
unsigned count;

struct Stats {
    unsigned frames=0, areas=0, full=0, peakGap=0, last=0;
    unsigned spriteChanges=0;
    const void* previous[18]{};
    uint64_t pixels=0, rows=0;
    void sampleSprites(){
        for(unsigned i=0;i<count;i++){
            const void* src=lv_image_get_src(lv_obj_get_child_by_type(stage,i,&lv_image_class));
            assert(src);
            if(previous[i] && src!=previous[i]) ++spriteChanges;
            previous[i]=src;
        }
    }
    void report(unsigned theme,const char* phase,unsigned duration){
        const double n=frames?frames:1;
        std::printf("v%s t%u %ux%upx %s ms=%u frames=%u fps=%.2f peak_gap_ms=%u "
                    "areas=%u areas/frame=%.2f invalid_px/frame=%.0f full_redraws=%u "
                    "prefix_rows/frame=%.1f prefix_MiB/s=%.2f sprite_changes=%u\n",
                    PET_VERSION,theme,count,count==18?28:40,phase,duration,frames,
                    1000.*frames/duration,peakGap,areas,areas/n,pixels/n,full,
                    rows/n,rows*width*2.*1000/duration/(1024.*1024),spriteChanges);
    }
};
Stats* stats=nullptr;

// Count post-merge rectangles individually and count one frame at the last
// callback. Mirror each version’s fixed-origin flush for the row estimate.
void flush(lv_display_t* display,const lv_area_t* a,uint8_t*){
    static int end=0;
    assert(a->x1>=0 && a->y1>=0 && a->x2<width && a->y2<height);
    end=std::max(end,int(a->y2+1));
    if(stats){
        const auto pixels=unsigned(a->x2-a->x1+1)*unsigned(a->y2-a->y1+1);
        stats->pixels+=pixels;
        stats->full+=pixels==width*height;
        ++stats->areas;
    }
    if(lv_display_flush_is_last(display)){
        const unsigned rows=(end>(count==9?448:360) || ui.scrolling() || ui.fullRefresh())?height:(end+3)&~3;
        std::memcpy(panel,screen,rows*sizeof(screen[0]));
        if(stats){
            ++stats->frames;
            stats->rows+=rows;
            stats->sampleSprites();
            const uint32_t now=lv_tick_get();
            stats->peakGap=std::max(stats->peakGap,now-stats->last);
            stats->last=now;
        }
        end=0;
    }
    lv_display_flush_ready(display);
}

// Outside the measured interval, compare the incremental frame and virtual
// panel to a complete repaint of the same pose. Detect trails and clipping.
void verifyFrame(){
    assert(!stats);
    lv_refr_now(nullptr);
    assert(!std::memcmp(screen,panel,sizeof screen));
    std::memcpy(reference,screen,sizeof screen);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    assert(!std::memcmp(reference,screen,sizeof screen));
}
struct Center {double x,y;};
Center center(){
    Center c{};
    for(unsigned i=0;i<count;i++){
        auto* icon=lv_obj_get_child_by_type(stage,i,&lv_image_class);
        assert(icon && !lv_obj_has_flag(icon,LV_OBJ_FLAG_HIDDEN));
        const int w=lv_obj_get_width(icon), h=lv_obj_get_height(icon);
        assert(w==(count==18?28:40) && h==w);
        const int x=lv_obj_get_x(icon),y=lv_obj_get_y(icon);
        assert(x>=0 && y>=0 && x+w<=lv_obj_get_width(stage) && y+h<=lv_obj_get_height(stage));
        c.x+=x+w*.5; c.y+=y+h*.5;
    }
    return {c.x/count,c.y/count};
}
void snapshot(unsigned theme){
    char path[80];
    std::snprintf(path,sizeof path,".pio/toy-%u-%u.rgb",count,theme);
    auto* file=std::fopen(path,"wb");
    assert(file);
    const auto n=std::fwrite(screen,1,sizeof screen,file);
    std::fclose(file);
    assert(n==sizeof screen);
}

// Both versions get the same 30 ms tilt stream and 2 ms UI service loop.
// No lv_refr_now in the measured intervals; let the real LVGL timer run.
void advance(int ms,bool rolling=false,unsigned theme=0){
    for(int t=0;t<ms;t+=2){
        lv_tick_inc(2);
        if(t%30==0){
            const double angle=tau*t/period;
            const double g=rolling?.8:0.;
            ui.setTilt(float(g*std::sin(angle)),float(g*std::cos(angle)),true);
        }
        ui.tick(lv_tick_get());
        lv_timer_handler();
        if(rolling && (t+2)%(period/4)==0){
            const auto c=center();
            std::printf("  @%dms centroid=(%.1f,%.1f)\n",t+2,c.x,c.y);
        }
        if(rolling && t+2==330) snapshot(theme);
    }
}

void run(unsigned theme){
    if(theme>1) ui.sideHold();
    advance(600);
    verifyFrame();
    const auto c=center();
    std::printf("theme %u start=(%.1f,%.1f)\n",theme,c.x,c.y);
    Stats motion;
    motion.sampleSprites();
    motion.last=lv_tick_get();
    stats=&motion;
    advance(period,true,theme);
    stats=nullptr;
    motion.report(theme,"roll",period);
    assert(motion.frames>0);
    if(count==9) assert(motion.spriteChanges>count);
    verifyFrame();
    advance(2400);
    verifyFrame();
    const auto a=center();
    Stats rest;
    rest.sampleSprites();
    rest.last=lv_tick_get();
    stats=&rest;
    advance(quietMs);
    stats=nullptr;
    rest.report(theme,"flat",quietMs);
    verifyFrame();
    const auto b=center();
    std::printf("  rest=(%.1f,%.1f) -> (%.1f,%.1f)\n",a.x,a.y,b.x,b.y);
}
}

int main(){
    setbuf(stdout,nullptr);
    lv_init();
    alignas(16) static uint8_t extra[96*1024];
    assert(lv_mem_add_pool(extra,sizeof extra));
    auto* display=lv_display_create(width,height);
    lv_display_set_buffers(display,screen,nullptr,sizeof screen,LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display,flush);
    ui.init();
    ui.configureSettings({nullptr,nullptr,nullptr},100,7);
    PetState s;
    s.weekday=1;
    s.link_live=s.paired=true;
    std::strcpy(s.time_str,"13:28");
    ui.applyState(s);
    ui.gotoPage(6);
    lv_refr_now(display);
    assert(ui.currentPage()==6 && !ui.scrolling());
    auto* page=lv_tileview_get_tile_active(lv_obj_get_child(lv_screen_active(),1));
    for(unsigned i=0;i<lv_obj_get_child_count(page);i++){
        auto* candidate=lv_obj_get_child(page,i);
        const auto n=lv_obj_get_child_count_by_type(candidate,&lv_image_class);
        if(n>count){count=n;stage=candidate;}
    }
    assert(stage && (count==9 || count==18));
    for(unsigned theme=1;theme<=3;theme++) run(theme);
}
