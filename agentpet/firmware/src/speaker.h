#pragma once
#include <stdint.h>

namespace Speaker {
// Most recent completed attempt. The audio task and status writer share the UI thread.
struct Diagnostics {
  const char* result = "idle";
  unsigned frames = 0;
  bool paOff = false;
  int driverError = 0;
  unsigned dmaFree = 0;
  unsigned attempts = 0;
};
const Diagnostics& diagnostics();
// 每次试听锁定本次音量；上电、重连和拖动滑块不会自动播放。
void test(bool muted, uint8_t percent);
bool playing();
void poll(bool muted, uint8_t level);
// Local LED meter. Only the input state, never audio, goes in device diagnostics.
void pollMeter(bool enabled, unsigned sensitivity=1);
uint8_t meterSource();
uint8_t meterGainDB(); // Verified ADC register setting, zero outside RX.
uint8_t meterLevel();
uint8_t meterBand();
// Mac Bridge：每包 1024 帧 32 kHz 单声道有符号小端 PCM。
void musicPacket(uint32_t id, uint32_t seq, const char* base64, bool last);
void musicStatus(uint32_t id);
void stopMusic(uint32_t id);
bool streaming();
bool notify(uint8_t sound, uint8_t percent);
const uint8_t* spectrum();
uint32_t blocks();
}
