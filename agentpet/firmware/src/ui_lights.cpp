#include "ui_manager.h"
#include "ui_widgets.h"
#include <cstdio>

using namespace Widgets;
namespace {
const char* const modes[]={"自动","常亮","呼吸灯","跑马灯","闪烁","彩虹","极光","流星","涟漪","星空","篝火","霓虹","麦克风"};
static_assert(sizeof(modes)/sizeof(*modes)==LedFx::Mic+1, "check lighting labels");
const char* const details[]={"五颗灯珠沿彩虹色环流动","蓝绿与紫色层层交融","彩色流星拖着光尾掠过","从中间向两侧扩散","点点星光交错亮起","琥珀色火光轻轻摇曳","双色光点交错穿梭"};
const char* const inputState[]={"等待试亮","正在启动","麦克风已开","本机音乐","提示音暂停","麦克风异常"};
const char* const sensitivities[]={"低","中","高"};
const char* const speeds[]={"慢","中","快"};
const char* const colors[]={"暖白","橙色","玫红","薄荷绿","天蓝","紫色"};
// Only mark the active option. The selected color stays visible on both themes.
void option(lv_obj_t* obj,bool selected,bool dark) {
  updateBackground(obj,selected?(dark?0x75dfbf:0x126c57):(dark?0x212936:0xefe7da));
  textColor(lv_obj_get_child(obj,0),selected?(dark?0x092a25:0xffffff):(dark?0xe3eaf4:0x413931));
}
}
void PetUiManager::configureLights(uint32_t stored,SaveLights save) {
  lights_=LedFx::Config::unpack(stored);
  save_lights_=save;
  updateLightEntry();
  updateControls(lv_tick_get());
}
void PetUiManager::lightPower(bool present) {
  lamp_.usb=present;
  if(!present) lamp_.testing=false;
}
bool PetUiManager::commitLights(const LedFx::Config& next) {
  const uint32_t data=next.pack();
  if(!data) return false;
  if(data!=lights_.pack() && save_lights_ && !save_lights_(data)) return false;
  lights_=next;
  updateLightEntry();
  return true;
}
void PetUiManager::updateLightEntry() {
  if(!lamp_.summary) return;
  char buf[44];
  snprintf(buf,sizeof buf,"%s · %u%%",modes[lights_.mode],unsigned(lights_.brightness));
  updateLabel(lamp_.summary,lights_.enabled?buf:"已关闭");
}
void PetUiManager::buildLights() {
  auto& l=lamp_;
  auto* p=l.panel=box(root_,0,0,320,480,0);
  lv_obj_add_flag(p,LV_OBJ_FLAG_CLICKABLE);
  auto action=[this](lv_obj_t* b) {
    lv_obj_add_flag(b,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b,onLight,LV_EVENT_SHORT_CLICKED,this);
    return b;
  };
  auto button=[p,action](int x,int y,int w,const char* title) {
    auto* b=action(box(p,x,y,w,40,11));
    caption(b,title,0,0,&titleFont,LV_ALIGN_CENTER);
    return b;
  };
  caption(p,"灯光设置",16,20,&titleFont);
  l.mode[LedFx::Mic]=button(101,7,112,"麦克风律动");
  l.toggle=button(221,7,85,"已开启");
  auto* strip=box(p,14,54,292,59,13);
  updateBackground(strip,0x17212e);
  for(unsigned i=0;i<LedFx::count;++i) l.sample[i]=box(strip,13+54*i,10,50,16,8);
  l.info=caption(strip,"",0,33,&smallFont,LV_ALIGN_TOP_MID);
  textColor(l.info,0xe6eef7);
  for(int i=0;i<LedFx::Mic;++i)
    l.mode[i]=button(14+74*(i%4),121+44*(i/4),70,modes[i]);
  for(int i=0;i<6;++i){
    l.swatch[i]=action(box(p,14+49*i,255,46,42,12));
    auto* dot=box(l.swatch[i],8,6,30,30,15);
    updateBackground(dot,LedFx::palette(i));
    lv_obj_set_style_border_width(l.swatch[i],2,0);
  }
  l.paletteNote=secondary(p,"",0,268,LV_ALIGN_TOP_MID);
  l.paceLabel=caption(p,"速度",18,313,&titleFont);
  for(int i=0;i<3;++i) l.pace[i]=button(78+i*78,302,72,speeds[i]);
  l.paceNote=secondary(p,"",-18,314,LV_ALIGN_TOP_RIGHT);
  auto* dimmer=surface(p,14,348,292,62);
  caption(dimmer,"灯带亮度",13,6,&titleFont);
  l.level=caption(dimmer,"",-13,6,&titleFont,LV_ALIGN_TOP_RIGHT);
  l.slider=lv_slider_create(dimmer);
  lv_obj_set_size(l.slider,248,9);
  lv_obj_set_pos(l.slider,22,38);
  lv_slider_set_range(l.slider,1,25);
  lv_obj_set_style_bg_color(l.slider,hex(0xe29838),LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(l.slider,hex(0xd48327),LV_PART_KNOB);
  lv_obj_set_ext_click_area(l.slider,12);
  lv_obj_add_event_cb(l.slider,onLight,LV_EVENT_VALUE_CHANGED,this);
  l.cancel=button(14,424,74,"取消");
  l.tryNow=button(96,424,112,"试亮 20 秒");
  l.save=button(216,424,90,"保存");
}
void PetUiManager::openLights() {
  if(modal()) return;
  if(!lamp_.panel) buildLights();
  auto& l=lamp_;
  l.draft=lights_;
  // Store the active mode's pace or sensitivity. While browsing the grid
  // preserve both choices so fast animations do not select a hot microphone.
  l.otherPace=1;
  l.epoch=lv_tick_get();
  l.open=true;
  l.testing=l.error=false;
  lv_slider_set_value(l.slider,l.draft.brightness,LV_ANIM_OFF);
  setHidden(l.panel,false);
  refreshLights(l.epoch);
}
void PetUiManager::refreshLights(uint32_t now) {
  auto& l=lamp_;
  l.lastDraw=now;
  const auto& c=l.draft;
  const bool single=c.mode>=LedFx::Solid && c.mode<=LedFx::Blink;
  const bool mic=c.mode==LedFx::Mic;
  const bool animate= c.mode!=LedFx::Auto && c.mode!=LedFx::Solid;
  const bool testable=c.enabled && l.usb;
  if(!lightTest(now) || !testable) l.testing=false;
  updateBackground(l.panel,dark_?0x0f1218:0xfaf5ec);
  option(l.toggle,c.enabled,dark_);
  updateLabel(lv_obj_get_child(l.toggle,0),c.enabled?"已开启":"已关闭");
  for(unsigned i=0;i<LedFx::count;++i){
    uint32_t rgb=mic && c.enabled ? MeterLights::pixel(l.levelNow,l.band,i):LedFx::pixel(c,now-l.epoch,i);
    // Keep the screen preview legible even at the lowest hardware setting.
    uint32_t intensity=150+4*c.brightness;
    auto preview=[intensity](unsigned v){return 23+((v&255)*intensity*232)/(255*255);};
    updateBackground(l.sample[i],(preview(rgb>>16)<<16)|(preview(rgb>>8)<<8)|preview(rgb));
  }
  char text[80];
  const char* hint=!c.enabled?"已关闭":!l.usb?"仅预览 · 请接 USB":l.testing?"正在试亮":
                   !l.clock?"等待校时":night_?"夜间熄灯":"屏幕预览";
  const char* color=single?colors[c.color]:c.mode==LedFx::Auto?"暖白示意":mic?inputState[l.source<=5?l.source:5]:"多色";
  if(mic && c.enabled && l.usb){
    const char* live=l.band==0?"低频":l.band==1?"中频":"高频";
    if(l.source==2 || l.source==3)
      snprintf(text,sizeof text,"%s  ·  %s  ·  %u / 5 颗",color,l.levelNow?live:"安静",unsigned(l.levelNow));
    else if(!l.source && !l.testing)
      snprintf(text,sizeof text,"%s  ·  %s",night_?"夜间熄灯":"麦克风未开",night_?"点试亮体验律动":"试亮或保存后启用");
    else snprintf(text,sizeof text,"%s  ·  %s",color,hint);
  } else snprintf(text,sizeof text,"%s  ·  %s  ·  %s",modes[c.mode],color,hint);
  updateLabel(l.info,l.error?"保存失败，请重试":text);
  for(int i=0;i<=LedFx::Mic;++i) option(l.mode[i],i==c.mode,dark_);
  if(!mic) {
    updateBackground(l.mode[LedFx::Mic],dark_?0x302a4a:0xe9e1fb);
    textColor(lv_obj_get_child(l.mode[LedFx::Mic],0),dark_?0xe2d1ff:0x573897);
  }
  for(int i=0;i<6;++i){
    setHidden(l.swatch[i],!single);
    if(single) {
      updateBackground(l.swatch[i],dark_?0x1a202b:0xefe7da);
      const auto stroke=hex(i==c.color?(dark_?0x75dfbf:0x126c57):(dark_?0x1a202b:0xefe7da));
      if(!lv_color_eq(lv_obj_get_style_border_color(l.swatch[i],0),stroke))
        lv_obj_set_style_border_color(l.swatch[i],stroke,0);
    }
  }
  setHidden(l.paletteNote,single);
  if(!single) updateLabel(l.paletteNote,c.mode==LedFx::Auto?"跟随桌宠状态、任务提醒和音乐律动":
    mic?(l.source==2 || l.source==3 ? "低频橙红 · 中频青绿 · 高频蓝紫" : "只在本机分析声音，不保存或上传音频"):details[c.mode-LedFx::Rainbow]);
  updateLabel(l.paceLabel,mic?"灵敏度":"速度");
  setHidden(l.paceNote,animate);
  updateLabel(l.paceNote,c.mode==LedFx::Auto?"跟随桌宠":"保持常亮");
  for(int i=0;i<3;++i){
    setHidden(l.pace[i],!animate);
    if(animate) {
      updateLabel(lv_obj_get_child(l.pace[i],0),mic?sensitivities[i]:speeds[i]);
      option(l.pace[i],i==c.speed,dark_);
    }
  }
  snprintf(text,sizeof text,"%u%%   /   上限 25%%",unsigned(c.brightness));
  updateLabel(l.level,text);
  option(l.cancel,false,dark_);
  option(l.save,true,dark_);
  updateBackground(l.tryNow,dark_?0x212936:0xefe7da);
  if(l.testing) snprintf(text,sizeof text,"停止  %us",unsigned(testSeconds-(now-l.startTest)/1000));
  updateLabel(lv_obj_get_child(l.tryNow,0),l.testing?text:!c.enabled?"灯光已关":!l.usb?"请接 USB":mic?"试律动 20 秒":"试亮 20 秒");
  if(testable) textColor(lv_obj_get_child(l.tryNow,0),dark_?0x75dfbf:0x126c57);
  else textColor(lv_obj_get_child(l.tryNow,0),dark_?0xa2adbc:0x766b5e);
}
void PetUiManager::onLight(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto& l=ui.lamp_;
  if(!l.open) return;
  auto* item=lv_event_get_current_target(e);
  const uint32_t now=lv_tick_get();
  l.error=false;
  if(item==l.cancel || item==l.save) {
    l.testing=false;
    if(item==l.save && !ui.commitLights(l.draft)){
      l.error=true;
    }else{
      l.open=false;
      setHidden(l.panel,true);
      ui.updateControls(now);
      ui.refreshSettings(now);
      return;
    }
  }else if(item==l.toggle) {
    l.draft.enabled=!l.draft.enabled;
    l.testing=false;
  }else if(item==l.slider) {
    l.draft.brightness=uint8_t(lv_slider_get_value(l.slider));
  }else if(item==l.tryNow) {
    if(l.draft.enabled && l.usb) {
      l.testing=!ui.lightTest(now);
      if(l.testing) l.startTest=l.epoch=now;
    }
  }else{
    for(int i=0;i<=LedFx::Mic;++i){
      if(item==l.mode[i]){
        if((i==LedFx::Mic)!=(l.draft.mode==LedFx::Mic)){
          if(i==LedFx::Mic) l.testing=false;
          const uint8_t last=l.draft.speed;
          l.draft.speed=l.otherPace;
          l.otherPace=last;
        }
        l.draft.mode=i; l.epoch=now;
      }
    }
    for(int i=0;i<6;++i){
      if(item==l.swatch[i]) l.draft.color=i;
      if(i<3 && item==l.pace[i]){l.draft.speed=i;l.epoch=now;}
    }
  }
  ui.refreshLights(now);
}
