#pragma once
#include <lvgl.h>
#include "pet_protocol.h"
#include "audio_level.h"
#include "led_effects.h"
#include "meter_lights.h"
#include "workday.h"
#include "eye_motion.h"
#include "toy_physics.h"

class PetUiManager {
 public:
  static constexpr uint8_t defaultVolume = AudioLevel::normal;
  using VolumeAction = bool (*)(uint8_t);
  void init(uint8_t volume = defaultVolume, VolumeAction preview = nullptr, VolumeAction save = nullptr);
  uint8_t volume() const { return volume_; }
  uint8_t playbackVolume() const;
  bool volumeOpen() const;
  void setPlaying(bool playing, bool music = false);
  void applyState(const PetState& st);
  void nextPage();
  void gotoPage(uint8_t idx);
  void setDarkTheme(bool dark);
  void setEyeBlink(bool closed);
  uint32_t eyeFrame() const {return eye_frame_;}
  bool eyesActive() const {
    return !eye_smile_ && !eye_asleep_ && !(music_ && music_motion_) &&
           !page_idx_ && !burnVisible() && !modal() && !scrolling();
  }
  void setThemeMode(uint8_t mode);
  enum ThemeMode : uint8_t { Automatic=0, Light=1, Dark=2 };
  uint8_t themeMode() const {return theme_mode_;}
  uint32_t themeChanges() const {return theme_changes_;}
  bool night() const {return night_;}
  bool quiet() const {return night_ || muted_ || !volume_;}
  bool modal() const {return lightsOpen() || volumeOpen() || wifiOpen() || infoOpen() || planOpen();}
  bool infoOpen() const;
  bool fullRefresh() const {return full_refresh_;}
  void setFullRefresh(bool value) {full_refresh_=value;}
  void diagnostics(uint32_t age, uint32_t cost, int rows);
  bool acknowledge();
  uint32_t takeAck();
  // A single side click is delayed for double-click detection. Drop it if
  // the destination changed while waiting (especially a newly arrived alert).
  struct SideTarget {
    uint32_t alert;
    int reminder;
    uint8_t page;
    bool blocked, burn, tip;
    bool matches(const SideTarget& now) const {
      return !blocked && !now.blocked && page == now.page && alert == now.alert
             && reminder == now.reminder && burn == now.burn && tip == now.tip;
    }
  };
  SideTarget sideTarget() const {
    return {event_, page_idx_ == 0 ? reminder_kind_ : -1, page_idx_,
            modal() || scrolling(), burnVisible(), tip_active_};
  }
  bool sideClick();
  void sideHold();
  void pet(bool shake=false);
  void audioMeter(const uint8_t* bands);
  bool motionEnabled() const {return music_motion_;}
  bool takeFinish();
  bool timerRunning() const {return timer_running_;}
  uint32_t remaining() const {return time_left_;}
  uint32_t activeAlert() const {return event_;}
  bool noticeVisible() const;
  uint32_t waterCount() const {return work_.count(0);}
  bool tryingPlan() const {return planner_.trial && !lv_obj_has_flag(planner_.trial,LV_OBJ_FLAG_HIDDEN) && planOpen();}
  void previewPlan(bool show);
  void advancePreview(const char* action="next");
  const Workday* previewDay() const {return tryingPlan() && planner_.previewOnly?&planner_.example:nullptr;}
  int trialTime() const { return tryingPlan()?planner_.example.minute():-1; }
  bool planOpen() const { return planner_.panel && !lv_obj_has_flag(planner_.panel,LV_OBJ_FLAG_HIDDEN); }
  const Workday& workday() const {return work_;}
  bool upgradeDay(const Workday::Previous& previous) {return work_.upgrade(previous);}
  bool restoreDay(const Workday::Record& data) {return work_.restore(data);}
  void planSaved(bool ok);
  bool takeHealthTone() {bool due=health_tone_; health_tone_=false;return due;}
  uint32_t pets() const {return pets_;}
  void tick(uint32_t now);
  bool dark() const { return dark_; }
  using SaveLights = bool (*)(uint32_t);
  void configureLights(uint32_t stored, SaveLights save);
  void lightPower(bool present);
  bool lightsOpen() const {return lamp_.open;}
  void meterState(uint8_t source,uint8_t level,uint8_t band) {
    lamp_.source=source; lamp_.levelNow=level; lamp_.band=band;
  }
  bool meterRequested(uint32_t now) const {
    return allowLights(now) && activeLights(now).mode==LedFx::Mic &&
           (!lamp_.open || lamp_.draft.mode==LedFx::Mic);
  }
  bool ledEnabled() const {return lights_.enabled;}
  const LedFx::Config& savedLights() const {return lights_;}
  static constexpr unsigned testSeconds=20;
  const LedFx::Config& activeLights(uint32_t now) const {
    return lightTest(now) ? lamp_.draft : lights_;
  }
  bool lightTest(uint32_t now) const {
    return lamp_.open && lamp_.testing && uint32_t(now-lamp_.startTest)<testSeconds*1000u;
  }
  bool allowLights(uint32_t now) const {
    return lamp_.usb && (!lamp_.open || lamp_.draft.enabled) && activeLights(now).enabled && (lightTest(now) || (lamp_.clock && !night_));
  }
  uint32_t lightElapsed(uint32_t now) const {return now-lamp_.epoch;}
  bool takeMuteToggle();
  struct Hardware {
    bool (*scan)();
    bool (*join)(const char*, const char*);
    bool (*restart)();
  };
  void configureSettings(Hardware actions, uint8_t brightness, uint8_t accessory);
  void networkStatus(const char* name, const char* route, int rssi);
  void networkResult(const char* name, int rssi, bool done, bool ok);
  bool wifiOpen() const;
  bool keyboardOpen() const { return wifi_.entering && !wifi_.joining && wifiOpen(); }
  uint8_t accessoryIndex() const { return accessory_idx_; }
  uint32_t accessoryChanges() const { return accessory_changes_; }
  uint8_t brightness() const { return brightness_; }
  uint8_t accessoryChoice() const { return accessory_choice_; }
  bool burnVisible() const { return burn_.active; }
  void setTilt(float x, float y, bool valid);
  struct ToyView {
    int fx,fy,cx,cy;
    uint32_t frame, turns, drops;
  };
  ToyView toyView() const {return toy_.view;}
  int toyTheme() const {return toy_.theme;}
  void showBurnToast(float amountUsd);
  uint8_t currentPage() const { return page_idx_; }
  bool scrolling() const;
  uint32_t pageAt() const { return page_at_; }
  uint32_t settingsPulls() const { return pulls_; }
  uint32_t swipeCount() const { return swipe_count_; }
  int lastSwipe() const { return last_swipe_; }
  uint32_t pageChanges() const { return page_changes_; }

 private:
  // Seven horizontal pages. Settings keeps its USB/Wi-Fi ID (8).
  static constexpr uint8_t kSettings = 7, kToy = 6, kPageCount = 7;
  static constexpr int drawerHeight = 444;
  lv_obj_t *drawer_clip_=nullptr, *drawer_=nullptr, *drawer_guard_=nullptr;
  lv_indev_t* pull_input_=nullptr;
  uint8_t origin_=0;
  bool pulling_=false, consume_click_=false, open_after_scroll_=false;
  uint32_t pulls_=0;
  void buildDrawer();
  void setPage(uint8_t page);
  void showDrawer(bool show, bool animate);
  int drawer_y_=0;
  static void drawerStep(void* owner,int32_t y);
  void positionDrawer(int y);
  void trackDrawer();
  void settleDrawer(bool animate);
  static void onPointer(lv_event_t* e);
  uint8_t page_idx_ = 0;
  lv_point_t swipe_start_{};
  uint32_t swipe_count_ = 0, page_at_ = 0;
  int last_swipe_ = 0;
  void finishSwipe(int dx, int dy);
  uint32_t page_changes_ = 0;
  static void onTileEvent(lv_event_t* event);
  bool dark_ = false;
  bool night_ = false, timed_dark_ = false, full_refresh_ = false, finished_ = false;
  uint8_t theme_mode_ = Automatic;
  uint32_t theme_changes_ = 0;
  uint32_t pets_ = 0, pet_start_ = 0, event_ = 0, local_read_ = 0, ack_ = 0, pressed_id_ = 0;
  uint32_t tip_start_=0, last_meter_=0;
  uint8_t detail_page_ = 2;
  bool happy_pet_ = false, tip_active_ = false;
  lv_obj_t *notice_=nullptr,*notice_text_=nullptr,*info_=nullptr,*info_lines_[7]{},*refresh_switch_=nullptr;
  lv_obj_t* levels_[12]{};
  uint8_t energy_=0;
  void buildInteraction();
  void refreshNotice(const PetState& s);
  void tip(const char* text);
  void clockMode(const PetState& s);
  void applyMode();
  static void onNotice(lv_event_t* e);
  static void onInfo(lv_event_t* e);
  void cancelBurn();

  lv_obj_t* root_ = nullptr;
  lv_obj_t* top_time_lbl_ = nullptr;
  lv_obj_t* top_bat_lbl_ = nullptr;
  lv_obj_t* wifi_icon_ = nullptr;
  lv_obj_t* usb_icon_ = nullptr;
  uint8_t volume_ = defaultVolume;
  VolumeAction preview_ = nullptr;
  VolumeAction save_ = nullptr;
  lv_obj_t* volume_btn_ = nullptr;
  lv_obj_t* volume_overlay_ = nullptr;
  lv_obj_t* slider_ = nullptr;
  lv_obj_t* volume_pct_ = nullptr;
  lv_obj_t* volume_hint_ = nullptr;
  lv_obj_t* mute_btn_ = nullptr;
  bool draft_muted_ = false, playing_ = false;
  lv_obj_t* quieter_ = nullptr;
  lv_obj_t* louder_ = nullptr;
  lv_obj_t* test_btn_ = nullptr;
  lv_obj_t* save_btn_ = nullptr;
  lv_obj_t* cancel_btn_ = nullptr;
  void buildVolumePanel();
  void updateVolumeText();
  void updateTestButton();
  static void onVolumeEvent(lv_event_t* event);
  lv_obj_t* tileview_ = nullptr;
  lv_obj_t* tiles_[kPageCount] = {};
  lv_obj_t* dots_[kPageCount] = {};
  void updateDots();

  Hardware hardware_{};
  uint8_t brightness_ = 100, accessory_choice_ = 7;
  struct {
    lv_obj_t *gain;
    bool gain_active;
    uint8_t gain_original;
    lv_point_t gain_press;
    lv_obj_t *network, *name, *link, *volume, *level, *brightness, *percent, *accessory, *style;
    lv_obj_t *automatic, *auto_text, *auto_track, *auto_knob, *theme[3], *restart, *confirm;
    uint32_t confirm_at;
    bool armed, confirm_ready;
  } settings_{};
  LedFx::Config lights_;
  SaveLights save_lights_=nullptr;
  struct Lighting {
    LedFx::Config draft;
    lv_obj_t *entry, *summary, *panel, *toggle, *sample[LedFx::count], *info;
    lv_obj_t *mode[LedFx::Mic+1], *swatch[6], *paletteNote, *pace[3], *paceNote, *paceLabel;
    lv_obj_t *slider, *level, *cancel, *tryNow, *save;
    bool open, testing, usb, clock, error;
    uint32_t epoch, startTest, lastDraw;
    uint8_t source, levelNow, band, otherPace;
  } lamp_{};
  void buildLights();
  void openLights();
  void refreshLights(uint32_t now);
  void updateLightEntry();
  bool commitLights(const LedFx::Config& config);
  static void onLight(lv_event_t* e);

  static constexpr unsigned kNetworkRows = 6;
  struct {
    lv_obj_t *panel, *title, *info, *back, *scan, *rows[kNetworkRows], *prev, *next;
    lv_obj_t *password, *keyboard, *connect;
    char names[30][33];
    int signals[30];
    unsigned count, first, selected;
    bool entering, scanning, joining;
  } wifi_{};
  void buildSettings(lv_obj_t* page);
  void refreshSettings(uint32_t now);
  void buildWifiPanel();
  void listNetworks(bool scan);
  void editPassword(unsigned index);
  void setAccessory(uint8_t choice);
  static void onSetting(lv_event_t* event);
  static void onNetwork(lv_event_t* event);

  // Page 1 核心组件
  lv_obj_t* face_ = nullptr;
  lv_obj_t* sparkle_ = nullptr;
  lv_obj_t* zzz_ = nullptr;
  uint32_t last_motion_ = 0;
  void animateFace(uint32_t now);
  lv_obj_t* eyes_[2] = {};
  static constexpr int eye_w=40, eye_h=46;
  alignas(4) uint16_t eye_pixels_[eye_w*eye_h]={};
  uint16_t shades_[65]={};
  lv_image_dsc_t eye_image_{};
  int eye_height_=40, eye_border_=0;
  bool eye_smile_=false, eye_asleep_=false;
  void buildEyes();
  uint32_t eye_frame_=0;
  void paintEyes(const EyeMotion::Pose& p);
  void styleEyes(int height,int border,bool happy,bool asleep,uint32_t color);
  lv_obj_t* cheeks_[2] = {};
  lv_obj_t* mouth_ = nullptr;
  lv_obj_t* accessory_ = nullptr;
  lv_obj_t* day_lbl_ = nullptr;
  lv_obj_t* mood_lbl_ = nullptr;
  PetMood mood_ = PetMood::IDLE;
  bool music_ = false;
  bool blink_ = false;
  uint8_t weekday_ = 7;
  uint8_t accessory_idx_ = 7;
  uint32_t accessory_changes_ = 0;
  void updateFace();
  void updateAccessory();
  static void onHomeClick(lv_event_t* event);
  lv_obj_t* home_ap_card_ = nullptr;
  lv_obj_t* home_ap_rem_ = nullptr;
  lv_obj_t* home_ap_today_ = nullptr;
  lv_obj_t* home_ap_days_ = nullptr;
  lv_obj_t* task_cards_[2] = {};
  lv_obj_t* task_titles_[2] = {};
  lv_obj_t* task_subtitles_[2] = {};
  lv_obj_t* printer_card_ = nullptr;
  lv_obj_t* home_x2d_bar_ = nullptr;
  lv_obj_t* home_x2d_lbl_ = nullptr;
  lv_obj_t* ams_lbl_ = nullptr;
  lv_obj_t* swatches_[4] = {};
  lv_style_t surface_style_{}, secondary_style_{};
  lv_obj_t* surface(lv_obj_t* parent, int x, int y, int w, int h, int radius = 14);
  lv_obj_t* secondary(lv_obj_t* parent, const char* text, int x, int y,
                      lv_align_t align = LV_ALIGN_TOP_LEFT);
  lv_obj_t* heading(lv_obj_t* page, const char* title, const char* status);
  void updatePages(const PetState& st);

  struct MeterRow { lv_obj_t *name, *bar, *amount; };
  struct {
    lv_obj_t *card, *tier, *balance, *holder, *period, *receipt, *sync, *empty;
    lv_obj_t *outer, *inner, *percent, *metrics[4];
    MeterRow tools[3];
  } plan_{};
  struct TaskRow { lv_obj_t *card, *dot, *title, *badge, *summary, *elapsed; };
  struct {
    lv_obj_t *sync, *stats[3], *empty;
    TaskRow rows[3];
  } board_{};
  struct {
    lv_obj_t *state, *arc, *pct, *file, *layers, *eta, *temps[3], *dots[4];
    MeterRow slots[4];
  } printer_{};
  struct {
    lv_obj_t *time, *date, *weather, *detail, *hint, *icon;
  } clock_{};

  Workday work_;
  struct Health {
    lv_obj_t *count, *bar, *hint, *button, *later;
  } health_[2]{};
  struct Planner {
    Workday::Plan draft;
    lv_obj_t *panel, *open, *status, *tabs[2], *days[7], *daybox, *values[4], *minus[4], *plus[4];
    lv_obj_t *names[4], *toggle, *hint, *save, *cancel, *end, *extend;
    bool prefs, previewOnly;
    Workday example;
    int sampleDay;
    lv_obj_t *mode, *manualBox, *trialStop, *demo, *trial, *back, *time, *phase, *log[2], *done[2], *snooze, *meeting, *advance, *again;
  } planner_{};
  lv_obj_t *shift_=nullptr, *meeting_=nullptr, *later_=nullptr, *health_notice_=nullptr, *defer_=nullptr;
  bool pairing_=false, health_tone_=false, save_error_=false;
  uint8_t announced_=0;
  uint32_t focus_ended_=0;
  int pressed_health_=-1, pressed_shift_=-1;
  void buildPlanner();
  void updatePlanner();
  void updateTrial();
  void trialStep(lv_obj_t* target);
  void updateWorkday();
  static void onPlan(lv_event_t* e);
  static void onHealthNotice(lv_event_t* e);
  lv_obj_t *timer_lbl_, *start_btn_, *reset_btn_, *switches_[4], *switch_text_[4];
  lv_obj_t* reminder_ = nullptr;
  int reminder_kind_ = -1, pressed_reminder_ = -1;
  bool timer_running_ = false, music_motion_ = true;
  bool mute_toggle_ = false, muted_ = false;
  uint32_t time_left_ = 1500000, last_tick_ = 0, last_health_ = 0;
  static void onControl(lv_event_t* event);
  void updateControls(uint32_t now);
  void updateDay(const PetState& st);

  static constexpr int kBodies = ToyPhysics::count;
  struct DiscView {
    lv_obj_t* sprite;
    float roll;
    int x,y,phase;
  };
  struct {
    lv_obj_t *stage, *tabs[3], *readout;
    ToyPhysics::Body bodies[kBodies];
    DiscView discs[kBodies];
    uint32_t last, drag_until, drawn, tilt_at, entered, readAt;
    uint8_t remainder;
    int lastAngle;
    bool touchMode;
    ToyView view;
    int theme, next;
    float tilt_x, tilt_y, drag;
    bool imu;
    lv_point_t press;
    bool moved, tilting;
  } toy_{};
  void buildPage7Toy(lv_obj_t* parent);
  void selectToy(int theme);
  void animateToy(uint32_t now);
  static void onToy(lv_event_t* event);

  // 烧钱纸钞提示浮层
  struct {
    lv_obj_t *overlay, *note, *corner, *amount, *edge;
    uint32_t start, last;
    bool active;
  } burn_{};
  void buildBurn();
  void animateBurn(uint32_t now);

  void buildTopBar();
  void buildPage1Home(lv_obj_t* parent);
  void buildPage2AgentPlan(lv_obj_t* parent);
  void buildPage3Agents(lv_obj_t* parent);
  void buildPage4Printer(lv_obj_t* parent);
  void buildPage5Clock(lv_obj_t* parent);
  void buildPage6Pomodoro(lv_obj_t* parent);
  void applyThemeColors();
};
