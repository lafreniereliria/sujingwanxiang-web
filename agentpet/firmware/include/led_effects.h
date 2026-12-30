#pragma once
#include <stdint.h>

namespace LedFx {
constexpr unsigned count = 5;
enum Mode : uint8_t { Auto, Solid, Breathe, Chase, Blink, Rainbow,
                      Aurora, Meteor, Ripple, Stars, Fire, Neon, Mic };

struct Config {
  bool enabled = true;
  uint8_t mode = Auto, color = 0, speed = 1, brightness = 5;

  // One atomic preference: version (4 bits), inverted payload (14), payload (14).
  uint32_t pack() const {
    if (mode > Mic || color >= 6 || speed > 2 || brightness < 1 || brightness > 25)
      return 0;
    // Keep all 3.6.19 words byte-for-byte. The two version nibbles differ
    // by two bits so no single bit flip can switch to another valid mode.
    const uint32_t version = mode < Aurora ? 0x10000000u : 0x20000000u;
    const uint32_t slot = mode < Aurora ? mode : mode - Aurora;
    const uint32_t data = uint32_t(enabled) | (slot << 1) |
                          (uint32_t(color) << 4) | (uint32_t(speed) << 7) |
                          (uint32_t(brightness) << 9);
    return version | ((data ^ 0x3fffu) << 14) | data;
  }

  static Config unpack(uint32_t word) {
    Config c;
    c.enabled = (word & 1) != 0;
    c.mode = ((word >> 1) & 7) + ((word >> 28) == 2 ? Aurora : 0);
    c.color = (word >> 4) & 7;
    c.speed = (word >> 7) & 3;
    c.brightness = (word >> 9) & 31;
    return word && c.pack() == word ? c : Config{};
  }
};

inline uint32_t palette(uint8_t index) {
  static const uint32_t colors[] = {
      0xfff2d6, 0xff8635, 0xff467d, 0x3bffad, 0x3594ff, 0xb66bff};
  return colors[index < 6 ? index : 0];
}

// LedArc::encode multiplies each channel by 181/256 and rounds down.
// Round up here so the encoded maximum equals the nearest 8-bit percentage.
inline uint8_t limit(uint8_t brightness) {
  if (!brightness) return 0;
  const uint32_t pct = brightness > 25 ? 25 : brightness;
  const uint32_t target = (pct * 255 + 50) / 100;
  return uint8_t((target * 256 + 180) / 181);
}

namespace detail {
// Integer smoothstep from 0 to 255, with zero slope at both ends.
inline uint32_t ease(uint32_t x) {
  return (x * x * (765 - 2 * x) + 32512) / 65025;
}

inline uint32_t shade(uint32_t rgb, uint32_t value) {
  const uint32_t r = ((rgb >> 16) * value + 127) / 255;
  const uint32_t g = (((rgb >> 8) & 255) * value + 127) / 255;
  const uint32_t b = ((rgb & 255) * value + 127) / 255;
  return (r << 16) | (g << 8) | b;
}

inline uint32_t wheel(uint32_t hue) {
  const uint32_t rise = hue & 255, fall = 255 - rise;
  switch (hue >> 8) {
    case 0: return 0xff0000 | (rise << 8);
    case 1: return (fall << 16) | 0x00ff00;
    case 2: return 0x00ff00 | rise;
    case 3: return (fall << 8) | 0x0000ff;
    case 4: return (rise << 16) | 0x0000ff;
    default: return 0xff0000 | fall;
  }
}

inline uint32_t mix(uint32_t a, uint32_t b, uint32_t t) {
  uint32_t result = 0;
  for (unsigned shift = 0; shift <= 16; shift += 8) {
    const uint32_t from = (a >> shift) & 255, to = (b >> shift) & 255;
    result |= ((from * (255 - t) + to * t + 127) / 255) << shift;
  }
  return result;
}

// Reproducible visual noise lets the screen and the strip agree even when
// their frame rates differ. No shared random sequence or timer is needed.
inline unsigned noise(uint32_t step) {
  step = step * 1664525u + 1013904223u;
  step ^= step >> 16;
  return (step * 22695477u) >> 24;
}

inline uint32_t keyframe(uint8_t mode, uint32_t step, unsigned i) {
  switch (mode) {
    case Aurora: {
      static const uint32_t sky[] = {0x15ff97, 0x00ecca, 0x24bfff, 0x4853ff,
                                    0x9d2aff, 0xc553ff, 0x486af9, 0x00d7e9};
      return sky[(step + i) % 8];
    }
    case Meteor: {
      // Move beyond the last LED once per pass so the tail can fade away.
      const unsigned head = step % (count + 1);
      if (head < i) return 0;
      static const uint8_t trail[count+1] = {255, 150, 76, 34, 14, 0};
      const unsigned behind = head - i;
      const uint32_t tint = wheel((step * 32 + 1536 - 55 * behind) % 1536);
      return shade(behind ? tint : mix(tint, 0xffffff, 82), trail[behind]);
    }
    case Ripple: {
      const unsigned radius = i > 2 ? i - 2 : 2 - i;
      const unsigned front = step % 3;
      const uint32_t hue = (step / 3 * 256 + radius * 60) % 1536;
      return shade(wheel(hue), radius == front ? 255 : 26);
    }
    case Stars: {
      static const uint32_t glint[] = {0xffde7c, 0x94eaff, 0xffb6f4, 0xeaf3ff};
      const unsigned rnd = noise(step);
      // Advance 1..3 positions each time, avoiding repeated flashes in place.
      const unsigned star = (step * 2 + (rnd & 1)) % count;
      if (i == star) return glint[(rnd >> 1) & 3];
      return shade(0x6333ff, 34 + noise(step + i * 19) / 5);
    }
    case Fire: {
      const unsigned heat = noise(step + i * 47);
      return heat < 128 ? mix(0x9e1600, 0xff5805, heat * 2)
                        : mix(0xff5805, 0xffcc3a, (heat - 128) * 2);
    }
    case Neon: {
      // Cyan and pink reflect off opposite ends and overlap at the centre.
      const unsigned span = count - 1, phase = step % (span * 2);
      const unsigned left = phase <= span ? phase : 2 * span - phase;
      const unsigned right = span - left;
      const unsigned a = i > left ? i - left : left - i;
      const unsigned b = i > right ? i - right : right - i;
      static const uint8_t glow[count] = {255, 72, 16, 0, 0};
      const unsigned blue = glow[a] + glow[b] / 2;
      return (uint32_t(glow[b]) << 16) | ((glow[a] * 219u / 255) << 8) |
             (blue > 255 ? 255 : blue);
    }
    default: return 0;
  }
}
}  // namespace detail

// Preview RGB only. Apply the brightness cap once at the hardware boundary.
// Auto shows warm white here. The live Auto effect comes from the bridge.
inline uint32_t pixel(const Config& c, uint32_t elapsedMs, unsigned i) {
  if (!c.enabled || i >= count) return 0;
  const unsigned speed = c.speed < 3 ? c.speed : 1;
  const uint32_t color = palette(c.color);
  switch (c.mode) {
    case Auto: return palette(0);
    case Mic: return 0;  // Live microphone data is supplied by the caller.
    case Solid: return color;
    case Breathe: {
      static const uint16_t halfMs[] = {3000, 1800, 1100};
      const uint32_t half = halfMs[speed];
      const uint32_t phase = elapsedMs % (2 * half);
      const uint32_t t = phase < half ? half - phase : phase - half;
      return detail::shade(color, detail::ease(t * 255 / half));
    }
    case Chase: {
      static const uint16_t stepMs[] = {500, 300, 180};
      static const uint8_t trail[count] = {255, 80, 25, 0, 0};
      const uint32_t head = (elapsedMs / stepMs[speed]) % count;
      return detail::shade(color, trail[(head + count - i) % count]);
    }
    case Blink: {
      // Hold, fade out, rest, fade in. Fastest full cycle is 640 ms.
      static const uint16_t quarterMs[] = {500, 300, 160};
      const uint32_t q = quarterMs[speed];
      const uint32_t t = elapsedMs % (4 * q);
      if (t < q) return color;
      if (t < 2 * q) return detail::shade(color, detail::ease((2 * q - t) * 255 / q));
      if (t < 3 * q) return 0;
      return detail::shade(color, detail::ease((t - 3 * q) * 255 / q));
    }
    case Rainbow: {
      static const uint16_t periodMs[] = {12000, 7200, 3600};
      const uint32_t period = periodMs[speed];
      const uint32_t phase = (elapsedMs % period + i * (period / count)) % period;
      return detail::wheel(phase * 1536 / period);
    }
    case Aurora: case Meteor: case Ripple: case Stars: case Fire: case Neon: {
      static const uint16_t stepMs[][3] = {
          {1800, 1050, 600}, {540, 340, 210}, {760, 480, 300},
          {1200, 760, 470}, {640, 410, 270}, {660, 420, 260}};
      const uint32_t ms = stepMs[c.mode - Aurora][speed];
      const uint32_t step = elapsedMs / ms;
      const uint32_t t = detail::ease((elapsedMs % ms) * 255 / ms);
      return detail::mix(detail::keyframe(c.mode, step, i),
                         detail::keyframe(c.mode, step + 1, i), t);
    }
    default: return 0;
  }
}
}  // namespace LedFx
