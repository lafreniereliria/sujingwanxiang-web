// Offscreen LVGL: count distinct local pixels, not just invalidations.
#include "ui_manager.h"
#include <cstdio>
#include <cassert>
#include <cstring>
#include <algorithm>
#include <initializer_list>

static uint16_t image[480*320], full[480*320];
static unsigned sent;
static uint32_t fingerprint(){
  unsigned h=2166136261u;
  // Avoid the moving reflection on the visor above the eyes.
  for(int y=91;y<115;y++)for(int x=108;x<146;x++)
    h=(h^image[320*y+x])*16777619u;
  return h;
}
int main(){
  lv_init();
  alignas(16) static uint8_t extra[96*1024];
  assert(lv_mem_add_pool(extra,sizeof(extra)));
  auto* display=lv_display_create(320,480);
  lv_display_set_buffers(display,image,nullptr,sizeof(image),LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(display,[](lv_display_t* d,const lv_area_t*,uint8_t*){
    if(lv_display_flush_is_last(d))++sent;
    lv_display_flush_ready(d);
  });
  PetUiManager ui;
  ui.init();
  PetState s;
  s.weekday=1;
  s.link_live=true;
  strcpy(s.time_str,"16:21");
  strcpy(s.date_str,"2026-12-29");
  ui.configureSettings({nullptr,nullptr,nullptr},100,1);
  for(auto mood:{PetMood::CODING,PetMood::IDLE}){
    s.mood=mood;
    ui.applyState(s);
    lv_refr_now(display);
    unsigned previous=fingerprint(),last=0,updates=0,maximum=0,start=sent;
    for(unsigned i=4;i<=32000;i+=4){
      lv_tick_inc(4);
      if(i%1000==0)ui.applyState(s);
#ifdef LEGACY_BLINK
      static bool closed=false;
      if((lv_tick_get()%3600>=3470)!=closed)ui.setEyeBlink(closed=!closed);
#endif
      ui.tick(lv_tick_get());
      lv_timer_handler();
      if(i%16==0){
        const unsigned hash=fingerprint();
        if(hash!=previous){
          ++updates;
          maximum=std::max(maximum,i-last);
          previous=hash;
          last=i;
        }
      }
    }
    printf("%s: visible eye changes %u in 32s (%.2f/s), max gap %ums, LCD flushes %u\n",
      mood==PetMood::CODING?"coding":"idle",updates,updates/32.f,maximum,sent-start);
#ifndef LEGACY_BLINK
    assert(updates>920 && maximum<=96);
#endif
  }
#ifndef LEGACY_BLINK
  for(int theme=0;theme<2;theme++){
    ui.setDarkTheme(theme);
    for(int mood=0;mood<8;mood++){
      s.mood=static_cast<PetMood>(mood);
      ui.applyState(s);
      ui.configureSettings({nullptr,nullptr,nullptr},100,mood%7);
      lv_tick_inc(11800-lv_tick_get()%11800+2496);
      unsigned poses=0,prev=0;
      for(int i=0;i<11;i++){
        ui.tick(lv_tick_get());
        lv_refr_now(display);
        const unsigned hash=fingerprint();
        if(hash!=prev) ++poses;
        prev=hash;
        memcpy(full,image,sizeof(full));
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(display);
        assert(memcmp(image,full,sizeof(full))==0);
        char name[100];
        snprintf(name,sizeof(name),".pio/eye-%d-%d-%d.rgb",theme,mood,i);
        FILE *f=fopen(name,"wb");assert(f);
        for(int y=62;y<142;y++)
          assert(fwrite(&image[320*y+80],2,160,f)==160);
        fclose(f);
        lv_tick_inc(32);
      }
      if(mood!=int(PetMood::DONE) && mood!=int(PetMood::SLEEPING)) assert(poses>=9);
    }
  }
  ui.gotoPage(2);
  lv_refr_now(display);
  const unsigned quiet=sent;
  for(int i=0;i<400;i++){lv_tick_inc(4);ui.tick(lv_tick_get());lv_timer_handler();}
  assert(ui.currentPage()==2 && sent==quiet);
  puts("PASS: continuous eyes, both themes, all moods, pixel-exact redraws and inactive page");
#endif
}
