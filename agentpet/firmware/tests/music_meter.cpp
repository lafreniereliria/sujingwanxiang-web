#include "music_meter.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

using MusicMeter::Analyzer;
using MusicMeter::Reading;

static constexpr unsigned N = 256;
static constexpr unsigned Rate = 16000;
static constexpr double Tau = 6.283185307179586;

static Reading tone(Analyzer& a, unsigned hz, int amplitude, unsigned frames,
                    unsigned rate = Rate, int offset = 0, unsigned sensitivity = 1) {
    int16_t pcm[N];
    Reading r{};
    for (unsigned t = 0; t < frames; ++t) {
        for (unsigned i = 0; i < N; ++i)
            pcm[i] = int16_t(offset + amplitude * std::sin(Tau * hz * (t*N + i) / rate));
        r = a.analyze(pcm, N, rate, sensitivity);
        assert(r.level <= 5 && r.band <= 2);
    }
    return r;
}

static void dynamics() {
    unsigned sums[3] = {};
    for (unsigned sens = 0; sens < 3; ++sens) {
        Analyzer a;
        unsigned counts[6] = {};
        for (unsigned t = 0; t < 180; ++t) {
            auto r = tone(a, 1000, 20000, 1, Rate, 0, sens);
            if (t == 0) assert(r.level == 5);
            if (t >= 60) assert(r.level >= 2 && r.level <= 3);
        }
        for (unsigned t = 0; t < 300; ++t) {
            const int amp = int(20000 + 3300 * std::sin(Tau * t / 30));
            auto r = tone(a, 1000, amp, 1, Rate, 0, sens);
            ++counts[r.level];
            sums[sens] += r.level;
        }
        std::printf("sensitivity %u: level histogram [%u,%u,%u,%u,%u,%u]\n",
                    sens,counts[0],counts[1],counts[2],counts[3],counts[4],counts[5]);
        assert(counts[0] == 0 && counts[5] == 0);
        assert(counts[3] && counts[2]);
        if (sens) assert(counts[4]);
        assert(tone(a, 1000, 6000, 120, Rate, 0, sens).level <= 3);
        assert(tone(a, 1000, 21000, 1, Rate, 0, sens).level == 5);
        assert(tone(a, 0, 0, 20, Rate, 0, sens).level == 0);
        a.reset();
        auto faint = tone(a, 1000, 80, 12, Rate, 0, sens);
        assert((faint.level > 0) == (sens == 2));
    }
    assert(sums[0] < sums[1] && sums[1] < sums[2]);
}

int main() {
    dynamics();
    Analyzer a;
    int16_t pcm[N] = {};
    assert(a.analyze(pcm, N, Rate).level == 0);
    unsigned seed = 42;
    for (int t = 0; t < 200; ++t) {
        for (auto& x : pcm) {
            seed = seed * 1664525u + 1013904223u;
            x = int16_t(800 + int(seed >> 26) - 32);
        }
        assert(a.analyze(pcm, N, Rate).level == 0);
    }
    assert(tone(a, 0, 0, 10, Rate, -10000).level == 0);
    for (unsigned rate : {8000u, 16000u, 32000u, 48000u, 96000u}) {
        const unsigned hz[] = {100, 900, 3400};
        for (unsigned b = 0; b < 3; ++b) {
            auto r = tone(a, hz[b], 8000, 32, rate, 900);
            assert(r.band == b && r.level >= 1);
        }
    }
    a.reset();
    const auto soft = tone(a, 1000, 200, 2).level;
    const auto medium = tone(a, 1000, 1400, 2).level;
    const auto loud = tone(a, 1000, 12000, 1).level;
    assert(soft >= 1 && soft < medium && medium < loud && loud == 5);
    const auto afterBeat = tone(a, 1000, 1200, 20).level;
    assert(afterBeat < loud);
    assert(tone(a, 1000, 1200, 230).level > afterBeat);
    assert(tone(a, 100, 10000, 5).band == 0);
    assert(tone(a, 4000, 10000, 1).band == 0);
    assert(tone(a, 4000, 10000, 4).band == 2);
    unsigned previous = 5;
    for (unsigned t = 0; t < 20; ++t) {
        const unsigned level = tone(a, 0, 0, 1).level;
        assert(level <= previous && previous - level <= 1);
        if (t < 3) assert(level == 5);
        previous = level;
    }
    assert(previous == 0);
    // A bass pulse over sustained mids, then return to the sustained sound.
    a.reset();
    for (unsigned t = 0; t < 48; ++t) {
        const bool beat = (t % 24) < 5;
        for (unsigned i = 0; i < N; ++i) {
            const double phase = Tau * (t*N + i) / Rate;
            pcm[i] = int16_t(900 * std::sin(phase * 750) +
                             (beat ? 12000 * std::sin(phase * 125) : 0));
        }
        auto r = a.analyze(pcm, N, Rate);
        if (t % 24 == 4) assert(r.level == 5 && r.band == 0);
        if (t % 24 == 23) assert(r.level <= 2 && r.band == 1);
    }
    int16_t extremes[4096];
    for (unsigned i = 0; i < 4096; ++i) extremes[i] = (i / 128) % 2 ? 32767 : -32768;
    assert(a.analyze(extremes, 4096, 8000).level > 0);
    assert(a.analyze(nullptr, N, Rate).level == 0);
    assert(a.analyze(pcm, 0, Rate).level == 0);
    assert(a.analyze(pcm, N, 0).level == 0);
    a.reset();
    assert(tone(a, 0, 0, 1).level == 0);
    std::printf("music_meter passed: %zu bytes, levels %u/%u/%u\n", sizeof(a),
                unsigned(soft), unsigned(medium), unsigned(loud));
}
