#include "led_effects.h"
#include <cassert>
#include <cstdio>

using namespace LedFx;
static_assert(LedFx::count == 5, "five physical LEDs");
static_assert(Auto == 0 && Solid == 1 && Breathe == 2 && Chase == 3 &&
              Blink == 4 && Rainbow == 5 && Aurora == 6 && Meteor == 7 &&
              Ripple == 8 && Stars == 9 && Fire == 10 && Neon == 11 && Mic == 12,
              "mode IDs are also preference slots");

static void defaults(const Config& c) {
  assert(c.enabled && c.mode == Auto && c.color == 0 && c.speed == 1 && c.brightness == 5);
}

static void preferences() {
  defaults(Config{});
  defaults(Config::unpack(0));
  defaults(Config::unpack(UINT32_MAX));
  Config c;
  for (unsigned on = 0; on < 2; ++on)
    for (c.mode = Auto; c.mode <= Mic; ++c.mode)
      for (c.color = 0; c.color < 6; ++c.color)
        for (c.speed = 0; c.speed < 3; ++c.speed)
          for (c.brightness = 1; c.brightness <= 25; ++c.brightness) {
            c.enabled = on != 0;
            const uint32_t key = c.pack();
            if (c.mode <= Rainbow) {
              // Independent fixture for every valid 3.6.19 preference.
              const uint32_t old = on + c.mode * 2 + c.color * 16 +
                                   c.speed * 128 + c.brightness * 512;
              assert(key == 0x10000000u + (16383 - old) * 16384 + old);
            } else {
              assert((key >> 28) == 2);
            }
            const Config d = Config::unpack(key);
            assert(key && d.enabled == c.enabled && d.mode == c.mode &&
                   d.color == c.color && d.speed == c.speed && d.brightness == c.brightness);
            for (unsigned bit = 0; bit < 32; ++bit)
              defaults(Config::unpack(key ^ (uint32_t(1) << bit)));
          }
  // Correct check bits but a field outside its supported range.
  const uint32_t bad[] = {6 << 1, 6 << 4, 3 << 7, 26 << 9};
  for (uint32_t field : bad) {
    const uint32_t data = field < 512 ? field | 512u : field;
    defaults(Config::unpack(0x10000000u | ((data ^ 0x3fffu) << 14) | data));
    const uint32_t v2 = 0x20000000u | ((data ^ 0x3fffu) << 14) | data;
    if (field == (6 << 1)) assert(Config::unpack(v2).mode == Mic);
    else defaults(Config::unpack(v2));
  }
  defaults(Config::unpack(0x1fffc000u));  // zero brightness
  const uint32_t invalidSlot = 512u | (7 << 1);
  defaults(Config::unpack(0x20000000u | ((invalidSlot ^ 0x3fffu) << 14) | invalidSlot));
  assert(limit(0) == 0 && limit(255) == limit(25));
  for (unsigned p = 1; p <= 25; ++p) {
    const unsigned maximum = limit(p);
    assert(maximum > limit(p-1));
    assert(maximum * 181 / 256 == (p * 255 + 50) / 100);
  }
}

static unsigned peak(uint32_t rgb) {
  unsigned value = 0;
  for (; rgb; rgb >>= 8) if ((rgb & 255) > value) value = rgb & 255;
  return value;
}

static void effects() {
  Config c;
  for (c.color = 0; c.color < 6; ++c.color) {
    assert(peak(palette(c.color)) == 255);
    for (uint8_t k = 0; k < c.color; ++k) assert(palette(c.color) != palette(k));
    for (c.mode = Auto; c.mode <= Mic; ++c.mode) {
      for (unsigned i = 0; i < count; ++i) {
        c.enabled = false;
        assert(!pixel(c, 0, i));
        c.enabled = true;
        c.brightness = 1;
        uint32_t rgb = pixel(c, UINT32_MAX, i);
        assert(rgb <= 0xffffffu);
        c.brightness = 25;
        assert(pixel(c, UINT32_MAX, i) == rgb);
        if (c.mode == Solid) assert(rgb == palette(c.color));
        if (c.mode == Auto) assert(rgb == palette(0));
        if (c.mode == Mic) assert(rgb == 0 && !pixel(c, 0, i));
      }
      assert(pixel(c, 0, count) == 0);
    }
  }
  c.color = 0;
  const unsigned steps[] = {500, 300, 180};
  const unsigned breathe[] = {6000, 3600, 2200};
  const unsigned blink[] = {2000, 1200, 640};
  const unsigned rainbow[] = {12000, 7200, 3600};
  for (c.speed = 0; c.speed < 3; ++c.speed) {
    c.mode = Chase;
    for (unsigned i = 0; i < count * 2; ++i) {
      const unsigned t = i * steps[c.speed];
      const unsigned head = peak(pixel(c, t, i % count));
      const unsigned tail = peak(pixel(c, t, (i + count - 1) % count));
      const unsigned end = peak(pixel(c, t, (i + count - 2) % count));
      assert(head == 255 && head > tail && tail > end && end > 0);
      assert(!pixel(c, t, (i + 1) % count));
    }
    for (c.mode = Breathe; c.mode <= Blink; c.mode += 2) {
      const unsigned period = c.mode == Breathe ? breathe[c.speed] : blink[c.speed];
      assert(period >= 500 && !pixel(c, period / 2, 0));
      unsigned last = 255;
      for (unsigned t = 0; t <= period; ++t) {
        const unsigned value = peak(pixel(c, t, 0));
        assert(pixel(c, t, 0) == pixel(c, t, count-1));
        assert(t <= period/2 ? value <= last : value >= last);
        assert(value <= last + 3 && last <= value + 3);
        last = value;
      }
      assert(last == 255);
    }
    c.mode = Rainbow;
    const unsigned period = rainbow[c.speed];
    for (unsigned i = 0; i < count; ++i) {
      assert(pixel(c, 0, i) == pixel(c, period, i));
      assert(pixel(c, period / count, i) == pixel(c, 0, (i + 1) % count));
      for (unsigned j = 0; j < i; ++j) assert(pixel(c, 0, i) != pixel(c, 0, j));
    }
  }
}

static unsigned delta(uint32_t a, uint32_t b) {
  unsigned largest = 0;
  for (unsigned shift = 0; shift <= 16; shift += 8) {
    const unsigned x = (a >> shift) & 255, y = (b >> shift) & 255;
    const unsigned d = x > y ? x - y : y - x;
    if (d > largest) largest = d;
  }
  return largest;
}

// Match the RGB cap and the GRB encoder to check animation at 5%.
static uint32_t atFivePercent(uint32_t rgb) {
  uint32_t out = 0;
  for (unsigned shift = 0; shift <= 16; shift += 8) {
    const unsigned channel = (rgb >> shift) & 255;
    const unsigned pwm = ((channel * limit(5) + 127) / 255) * 181 / 256;
    assert(pwm <= 13);
    out |= pwm << shift;
  }
  return out;
}

static void multicolor() {
  Config c;
  for (c.mode = Rainbow; c.mode <= Neon; ++c.mode) {
    for (c.speed = 0; c.speed < 3; ++c.speed) {
      Config other = c;
      other.color = 5;
      unsigned changes[count] = {};
      uint32_t prior[count] = {};
      for (unsigned t = 0; t < 24000; t += 33) {
        unsigned brightest = 0;
        for (unsigned i = 0; i < count; ++i) {
          const uint32_t rgb = pixel(c, t, i);
          assert(rgb <= 0xffffff && rgb == pixel(other, t, i));
          assert(delta(rgb, pixel(c, t+1, i)) <= 4); // no sharp colour cuts
          if (c.mode == Ripple) assert(rgb == pixel(c, t, count-1-i));
          if (c.mode == Fire)
            assert((rgb>>16) > ((rgb>>8)&255) && ((rgb>>8)&255) > (rgb&255));
          const uint32_t value = atFivePercent(rgb);
          if (peak(value) > brightest) brightest = peak(value);
          if (value != prior[i]) ++changes[i];
          prior[i] = value;
        }
        assert(brightest >= 3);
      }
      for (unsigned n : changes) assert(n >= 10);
    }
  }
  c.speed = 1;
  c.mode = Aurora;
  for (unsigned i = 1; i < count; ++i)
    assert(pixel(c, 1050, i-1) == pixel(c, 0, i));
  c.mode = Meteor;
  for (unsigned i = 0; i < count; ++i) {
    assert(peak(pixel(c, i*340, i)) == 255);
    if (i) assert(peak(pixel(c, i*340, i-1)) == 150);
  }
  assert(pixel(c, 0, 0) != pixel(c, 6*340, 0));
  c.mode = Ripple;
  for (unsigned i = 0; i <= 2; ++i) assert(peak(pixel(c, i*480, 2-i)) == 255);
  c.mode = Stars;
  unsigned last = count, seen = 0;
  for (unsigned j = 0; j < 64; ++j) {
    unsigned stars = 0;
    for (unsigned i = 0; i < count; ++i) {
      if (peak(pixel(c, j*760, i)) == 255) {
        assert(i != last);
        ++stars;
        seen |= 1u << i;
        last = i;
      }
    }
    assert(stars == 1);
  }
  assert(seen == (1u << count)-1);
  c.mode = Neon;
  for (unsigned i = 0; i < count; ++i)
    assert(pixel(c, 4*420, i) == pixel(c, 0, count-1-i));
  assert(peak(pixel(c, 2*420, 2)) == 255);
}

int main() {
  preferences();
  effects();
  multicolor();
  puts("PASS: 11700 settings incl. 5400 legacy, bit errors, 25 levels, 5 pixels, 13 modes incl. Mic and 3 speeds");
}
