#include "speaker.h"
#include "music_meter.h"
#include "radio.h"
#include <Arduino.h>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <mbedtls/base64.h>
#include "audio_level.h"
#include "board_i2c.h"
#include "board_pins_35b.h"

namespace Speaker {
namespace {
constexpr i2s_port_t port = I2S_NUM_0;
constexpr int toneRate = 16000, musicRate = 32000;
constexpr int block = 256;
constexpr int packet = 1024;
constexpr int capacity = packet * 32;  // 1.024 s in PSRAM, allocated only on first playback.
constexpr int buffers = 16;
constexpr int toneFrames = 10 * block;
constexpr int pauseFrames = 5 * block;
constexpr int totalFrames = 2 * toneFrames + pauseFrames;
constexpr uint8_t codec = I2C_ADDR_ES8311;
constexpr uint8_t expander = I2C_ADDR_TCA9554;
constexpr uint8_t paBit = 1U << TCA_PIN_PA_CTRL;
constexpr uint8_t volume = 0xBF;  // 0 dB，音量曲线统一由 AudioLevel 处理
float tonePeak = 0;
uint8_t chime = 0;
uint8_t bands[12]{};
uint32_t samplesAnalyzed = 0;
// 256 PCM samples at 32 kHz, bins 1,2,3,4,6,8,12,16,24,32,48,64.
// Sample every fifth output block. No microphone, decoder or heap allocation.
void analyze(const int16_t* pcm) {
  static constexpr float coeff[]={1.999398f,1.997591f,1.994581f,1.990369f,1.978353f,
      1.961571f,1.913881f,1.847759f,1.662939f,1.414214f,.765367f,0.f};
  ++samplesAnalyzed;
  for(int k=0;k<12;++k) {
    float a=0,b=0;
    for(int i=0;i<block;++i) {
      const float y=coeff[k]*a-b+pcm[2*i];
      b=a;a=y;
    }
    const float power=fmaxf(0,a*a+b*b-coeff[k]*a*b);
    const int height=int(fminf(255.f,.22f*sqrtf(sqrtf(power))));
    bands[k]=max(height,int(bands[k])*3/4);
  }
}
struct Music {
  uint32_t id, next, lastRx, underruns;
  int head, queued;
  bool last;
  float gain;
} music{};
int16_t* ring = nullptr;
int rate = toneRate;
enum class Stage { idle, reset, settle, play, drain };
Stage stage = Stage::idle;
uint32_t started, stageAt;
int frames;
bool installed;
Diagnostics last;
esp_err_t driverError;
unsigned dmaFree;

// 与屏幕复用 TCA9554。先写输出锁存器再切输出模式，不改变其他 IO。
bool amplifier(bool on) {
  uint8_t out, cfg;
  if (!readReg8(expander, 1, out) || !readReg8(expander, 3, cfg)) return false;
  if (!writeReg8(expander, 1, on ? out | paBit : out & ~paBit)) return false;
  if ((cfg & paBit) && !writeReg8(expander, 3, cfg & ~paBit)) return false;
  return readReg8(expander, 0, out) && bool(out & paBit) == on;
}

// The ES8311 and I2S0 have a single owner. A chime, test or playback always
// releases the receive driver first. All calls are on the UI/audio thread.
struct Reactive {
  enum Source : uint8_t { Off, Starting, Microphone, Playback, Paused, Error };
  Source source=Off;
  unsigned sensitivity=1;
  uint8_t appliedScale=0;
  MusicMeter::Analyzer analyzer{};
  MusicMeter::Reading reading{};
  uint32_t since=0, lastData=0;
  bool rx=false, configured=false;
  void clear() { analyzer.reset(); reading={}; }
  void release() {
    if(rx){
      // Silence the input path, drop queued DMA samples and release clocks.
      writeReg8(codec,0x0A,0x4C);
      writeReg8(codec,0x00,0x1F);
      i2s_driver_uninstall(port);
      rx=false;
    }
    configured=false;
    appliedScale=0;
    source=Off;
    clear();
  }
  void fail() {
    release();
    source=Error;
    since=millis();
  }
  void begin() {
    uint8_t hi,lo;
    if(!amplifier(false) || !readReg8(codec,0xFD,hi) || hi!=0x83 ||
       !readReg8(codec,0xFE,lo) || lo!=0x11) return fail();
    i2s_config_t cfg{};
    cfg.mode=static_cast<i2s_mode_t>(I2S_MODE_MASTER|I2S_MODE_RX);
    cfg.sample_rate=toneRate;
    cfg.bits_per_sample=I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format=I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format=I2S_COMM_FORMAT_STAND_I2S;
    cfg.mclk_multiple=I2S_MCLK_MULTIPLE_256;
    cfg.dma_buf_count=5;
    cfg.dma_buf_len=block;
    if(i2s_driver_install(port,&cfg,0,nullptr)!=ESP_OK) return fail();
    rx=true;
    i2s_pin_config_t pins{};
    pins.mck_io_num=I2S_MCLK_PIN;
    pins.bck_io_num=I2S_SCLK_PIN;
    pins.ws_io_num=I2S_LRCK_PIN;
    pins.data_out_num=I2S_PIN_NO_CHANGE;
    pins.data_in_num=I2S_ASDOUT_PIN;
    if(i2s_set_pin(port,&pins)!=ESP_OK || !writeReg8(codec,0x00,0x1F)) return fail();
    source=Starting;
    since=millis();
  }
  // ES8311 REG16[2:0] is ADC_SCALE, in 6 dB steps. Keep the clock,
  // polarity and other fields intact. Only touch it on RX start or change.
  uint8_t wantedScale() const { return uint8_t(2+sensitivity); }
  bool applyGain() {
    uint8_t prev,actual;
    if(!readReg8(codec,0x16,prev)) return false;
    const uint8_t next=(prev & 0xF8) | wantedScale();
    if(!writeReg8(codec,0x16,next) || !readReg8(codec,0x16,actual) ||
       (actual & 7)!=wantedScale()) return false;
    appliedScale=actual & 7;
    clear();
    source=Starting;
    since=lastData=millis();
    return true;
  }
  bool adc() {
    // ES8311 analog MIC1, Philips 16-bit, 4.096 MHz MCLK. Keep the DAC muted.
    static constexpr uint8_t settings[][2]={
      {0x00,0x00},{0x00,0x80},{0x01,0x3F},{0x02,0x00},{0x03,0x10},
      {0x04,0x10},{0x05,0x00},{0x06,0x03},{0x07,0x00},{0x08,0xFF},
      {0x09,0x0C},{0x0A,0x0C},{0x31,0x60},{0x0D,0x01},{0x0E,0x02},
      {0x1C,0x6A},{0x14,0x1A},{0x17,0xBF}};
    for(const auto& pair:settings) if(!writeReg8(codec,pair[0],pair[1])) return false;
    uint8_t value;
    return readReg8(codec,0x0A,value) && value==0x0C &&
           readReg8(codec,0x0E,value) && value==0x02 &&
           readReg8(codec,0x14,value) && (value & 0x5F)==0x1A &&
           readReg8(codec,0x17,value) && value==0xBF;
  }
  void receive(uint32_t now) {
    if(!configured){
      if(now-since<20) return;
      if(!adc() || !applyGain()) return fail();
      configured=true;
      return;
    }
    if(wantedScale()!=appliedScale){
      // Drain more than five queued 16 ms DMA blocks before metering again.
      if(!applyGain()) return fail();
      return;
    }
    // Drain at most the pending ring. Never wait for an audio frame.
    int16_t pcm[2*block];
    for(int k=0;k<5;++k){
      size_t bytes=0;
      esp_err_t e=i2s_read(port,pcm,sizeof pcm,&bytes,0);
      if((e!=ESP_OK && e!=ESP_ERR_TIMEOUT) || bytes%4 || bytes>sizeof pcm) return fail();
      if(!bytes) break;
      lastData=now;
      if(now-since<120) continue; // discard reset transient and stale slots
      // The mono ADC may occupy only one time slot. Select the one with
      // the larger AC span, regardless of left/right DMA ordering.
      const unsigned n=bytes/4;
      int lo[2]={32767,32767},hi[2]={-32768,-32768};
      for(unsigned i=0;i<2*n;i++){
        const unsigned j=i%2;
        if(pcm[i]<lo[j]) lo[j]=pcm[i];
        if(pcm[i]>hi[j]) hi[j]=pcm[i];
      }
      const unsigned slot=hi[1]-lo[1]>hi[0]-lo[0];
      for(unsigned i=0;i<n;++i) pcm[i]=pcm[2*i+slot];
      static_assert(toneRate==16000,"mic analyzer rate");
      reading=analyzer.microphone(pcm,n,sensitivity);
      source=Microphone;
    }
    if(now-lastData>350) fail();
  }
  void poll(bool enabled) {
    const uint32_t now=millis();
    if(!enabled) {
      if(source!=Off || rx) release();
      return;
    }
    if(stage!=Stage::idle) {
      const Source next=music.id ? Playback : Paused;
      if(next!=source){clear();source=next;}
      return;
    }
    if(source==Error && now-since<3000) return;
    if(!rx){clear();begin();return;}
    receive(now);
  }
  void played(const int16_t* stereo){
    if(source!=Playback) return;
    int16_t mono[block];
    for(int i=0;i<block;++i) mono[i]=stereo[2*i];
    reading=analyzer.analyze(mono,block,musicRate,sensitivity);
  }
} meter;

const char* startI2S() {
  i2s_config_t cfg{};
  cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = rate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  cfg.dma_buf_count = rate == musicRate ? buffers : 8;
  cfg.dma_buf_len = block;
  cfg.tx_desc_auto_clear = true;
  driverError = i2s_driver_install(port, &cfg, 0, nullptr);
  if (driverError != ESP_OK) return "i2s_install";
  installed = true;
  i2s_pin_config_t pins{};
  pins.mck_io_num = I2S_MCLK_PIN;
  pins.bck_io_num = I2S_SCLK_PIN;
  pins.ws_io_num = I2S_LRCK_PIN;
  pins.data_out_num = I2S_DSDIN_PIN;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  driverError = i2s_set_pin(port, &pins);
  if (driverError != ESP_OK) return "i2s_pin";
  driverError = i2s_zero_dma_buffer(port);
  return driverError == ESP_OK ? nullptr : "i2s_zero";
}

bool configureDAC() {
  // 两种采样率均由 MCLK = 256 * Fs 驱动。
  static constexpr uint8_t regs[][2] = {
      {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F}, {0x02, 0x00},
      {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00}, {0x06, 0x03},
      {0x07, 0x00}, {0x08, 0xFF}, {0x09, 0x0C}, // Philips I2S, 16 bit
      {0x32, volume}, {0x0D, 0x01}, {0x12, 0x00}, {0x13, 0x10},
      {0x37, 0x08}, {0x31, 0x00}};
  for (const auto& pair : regs)
    if (!writeReg8(codec, pair[0], pair[1])) return false;
  uint8_t v;
  return readReg8(codec, 0x32, v) && v == volume &&
         readReg8(codec, 0x09, v) && v == 0x0C;
}

int16_t sample(int n) {
  const bool second = n >= toneFrames + pauseFrames;
  if (second) n -= toneFrames + pauseFrames;
  if (n >= toneFrames) return 0;
  // 首尾各 10 ms 淡入淡出，避免阶跃爆音。
  const int edge = min(160, min(n, toneFrames - 1 - n));
  static const int pitches[][2]={{660,880},{730,730},{470,370},{640,920},{880,620}};
  const float hz = pitches[chime][second ? 1:0];
  return static_cast<int16_t>(tonePeak * edge / 160 * sinf(2.0f * PI * hz * n / toneRate));
}

void finish(const char* result) {
  const bool off = amplifier(false);
  last.result = result;
  last.frames = unsigned(frames);
  last.paOff = off;
  last.driverError = driverError;
  last.dmaFree = dmaFree;
  ++last.attempts;
  if (installed) {
    writeReg8(codec, 0x31, 0x60);
    writeReg8(codec, 0x00, 0x1F);
    i2s_driver_uninstall(port);
    installed = false;
  }
  stage = Stage::idle;
  if(chime) {
    Radio::reply("{\"evt\":\"notice_done\",\"kind\":%u,\"result\":\"%s\",\"frames\":%d,\"pa_off\":%s}\n",
                 unsigned(chime),result,frames,off?"true":"false");
    chime=0;
    return;
  }
  memset(bands,0,sizeof bands);
  if (music.id) {
    Radio::reply("{\"evt\":\"music_done\",\"id\":%u,\"result\":\"%s\",\"frames\":%d,"
                  "\"underruns\":%u,\"pa_off\":%s}\n", music.id, result, frames,
                  music.underruns, off ? "true" : "false");
    music = {};
    return;
  }
  Radio::reply("{\"evt\":\"speaker_test\",\"result\":\"%s\",\"frames\":%d,\"pa_off\":%s}\n",
                result, frames, off ? "true" : "false");
}

void beginPlayback() {
  meter.release();
  rate = music.id ? musicRate : toneRate;
  frames = 0;
  driverError = ESP_OK;
  dmaFree = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  uint8_t hi, lo;
  if (!amplifier(false)) return finish("pa_error");
  if (!readReg8(codec, 0xFD, hi) || !readReg8(codec, 0xFE, lo) || hi != 0x83 || lo != 0x11)
    return finish("codec_id_error");
  if (const char* error = startI2S()) return finish(error);
  if (!writeReg8(codec, 0x00, 0x1F)) return finish("reset_error");
  stage = Stage::reset;
  started = stageAt = millis();
}

void pump(uint8_t level) {
  const float target = AudioLevel::gain(level);
  // 刷屏可能占用几十毫秒，每次尽量填满 DMA；写入永不等待。
  for (int b = 0; b < buffers; ++b) {
    if (music.id && !music.queued) return;
    int16_t pcm[block * 2];
    for (int i = 0; i < block; ++i) {
      int16_t v;
      if (music.id) {
        const float g = music.gain + (target - music.gain) * (i + 1) / block;
        v = static_cast<int16_t>(ring[music.head + i] * g);
      } else {
        v = sample(frames + i);
      }
      pcm[2 * i] = pcm[2 * i + 1] = v;
    }
    size_t bytes = 0;
    const esp_err_t err = i2s_write(port, pcm, sizeof(pcm), &bytes, 0);
    if (err != ESP_OK && err != ESP_ERR_TIMEOUT) return finish("write_error");
    if (!bytes) return;
    if (bytes != sizeof(pcm)) return finish("short_write");
    frames += block;
    if (music.id) {
      meter.played(pcm);
      if ((frames/block)%5==0) analyze(pcm);
      music.gain = target;
      music.head = (music.head + block) % capacity;
      music.queued -= block;
      if (!music.queued && !music.last) ++music.underruns;
    }
    if (music.id ? music.last && !music.queued : frames == totalFrames) {
      stage = Stage::drain;
      stageAt = millis();
      return;
    }
  }
}
}  // namespace

void pollMeter(bool enabled, unsigned sensitivity){
  meter.sensitivity=sensitivity<=2?sensitivity:1;
  meter.poll(enabled);
}
uint8_t meterSource(){return meter.source;}
uint8_t meterGainDB(){return meter.appliedScale*6;}
uint8_t meterLevel(){return meter.reading.level;}
uint8_t meterBand(){return meter.reading.band;}
const Diagnostics& diagnostics() { return last; }
bool playing() { return stage != Stage::idle; }
bool streaming() { return music.id != 0; }
const uint8_t* spectrum(){return bands;}
uint32_t blocks(){return samplesAnalyzed;}
bool notify(uint8_t sound, uint8_t percent) {
  if(!percent || !sound || sound>4 || playing()) return false;
  chime=sound;
  tonePeak=32767.f * AudioLevel::gain(min<uint8_t>(percent,AudioLevel::noticeMax));
  beginPlayback();
  return playing();
}

void test(bool muted, uint8_t percent) {
  if (muted || percent == 0 || playing()) {
    Radio::reply("{\"evt\":\"speaker_test\",\"result\":\"%s\"}\n", playing() ? "busy" : "muted");
    return;
  }
  tonePeak = 32767.0f * AudioLevel::gain(percent);
  beginPlayback();
}

void stopMusic(uint32_t id) {
  if (id && id == music.id) finish("stopped");
}

void musicPacket(uint32_t id, uint32_t seq, const char* data, bool last) {
  if (!id || !data || strlen(data) != 2732) {
    Radio::reply("{\"evt\":\"music_error\",\"id\":%u,\"result\":\"bad_packet\"}\n", id);
    return;
  }
  if(!seq && chime) finish("interrupted");
  if (!seq && !playing()) {
    if (!ring) ring = static_cast<int16_t*>(ps_malloc(capacity * sizeof(int16_t)));
    if (!ring) {
      Radio::reply("{\"evt\":\"music_error\",\"id\":%u,\"result\":\"memory\"}\n", id);
      return;
    }
    music.id = id;
    beginPlayback();
    if (!music.id) return;
  }
  if (music.id != id || seq > music.next) {
    Radio::reply("{\"evt\":\"music_error\",\"id\":%u,\"result\":\"busy_or_sequence\"}\n", id);
    return;
  }
  if (seq == music.next && !music.last && music.queued <= capacity - packet) {
    // 写指针始终按整包对齐。丢失 ACK 后重复的 seq 只重发回执。
    const int tail = (music.head + music.queued) % capacity;
    size_t used = 0;
    if (mbedtls_base64_decode(reinterpret_cast<uint8_t*>(ring + tail), packet * 2, &used,
                              reinterpret_cast<const uint8_t*>(data), 2732) || used != packet * 2)
      return finish("decode_error");
    music.queued += packet;
    music.last = last;
    music.lastRx = millis();
    ++music.next;
  }
  musicStatus(id);
}

void musicStatus(uint32_t id) {
  if (!id || id != music.id) {
    Radio::reply("{\"evt\":\"music_idle\"}\n");
    return;
  }
  Radio::reply("{\"evt\":\"music_ack\",\"id\":%u,\"next\":%u,\"queued\":%d,\"underruns\":%u}\n",
                id, music.next, music.queued, music.underruns);
}

void poll(bool muted, uint8_t level) {
  if (stage == Stage::idle) return;
  const uint32_t now = millis();
  if (muted && !music.id) return finish("muted");
  if (now - (music.id ? music.lastRx : started) > 2000) return finish("timeout");
  if (stage == Stage::reset && now - stageAt >= 20) {
    if (!configureDAC()) return finish("codec_config_error");
    stage = Stage::settle;
    stageAt = millis();
  } else if (stage == Stage::settle && now - stageAt >= 80) {
    if (music.id && !music.last && music.queued < 8 * packet) return;
    if (!amplifier(true)) return finish("pa_error");
    stage = Stage::play;
  } else if (stage == Stage::play) {
    pump(muted ? 0 : level);
  } else if (stage == Stage::drain && now - stageAt >= 168) {
    finish("tx_complete");
  }
}
}  // namespace Speaker
