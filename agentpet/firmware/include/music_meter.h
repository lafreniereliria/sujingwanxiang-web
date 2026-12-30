#pragma once
#include <stdint.h>

namespace MusicMeter {

struct Reading {
    uint8_t level; // 0 = dark, 1..5 = number of illuminated pixels
    uint8_t band;  // 0 = bass, 1 = mid, 2 = treble
};

// One instance per mono PCM stream. All state stays in the instance.
struct Analyzer {
    void reset() { *this = Analyzer{}; }

    // Near the microphone gate, let speech move several pixels even if
    // playback's much larger initial reference has not decayed yet.
    Reading microphone(const int16_t* mono, unsigned n, unsigned sensitivity) {
        return analyze(mono,n,16000,sensitivity,true);
    }

    Reading analyze(const int16_t* mono, unsigned n, unsigned sampleRate,
                    unsigned sensitivity = 1, bool liveMic = false) {
        if (!mono || !n || sampleRate < 8000 || sampleRate > 96000) {
            reset();
            return {0, 0};
        }
        if (sensitivity > 2) sensitivity = 1;
        if (rate_ != sampleRate || liveMic != liveMic_) {
            reset();
            rate_ = sampleRate;
            liveMic_ = liveMic;
            if (liveMic_) averageQ4_ = gateFor(sensitivity) * 3 * 16;
            dcCoef_ = coefficient(94);      // pi * 30 Hz
            bassCoef_ = coefficient(754);   // pi * 240 Hz
            midCoef_ = coefficient(6283);   // pi * 2 kHz
            // Seed from the mean so startup DC does not look like a beat.
            unsigned count = n < 256 ? n : 256;
            int32_t sum = 0;
            for (unsigned i = 0; i < count; ++i) sum += mono[i];
            bass_ = mid_ = 4 * sum / int32_t(count);
            dc_ = bass_ * 16;
        }
        // Bound accumulators and keep timing when given a long buffer.
        while (n) {
            const unsigned count = n < rate_ / 50 ? n : rate_ / 50;
            process(mono, count, sensitivity);
            mono += count;
            n -= count;
        }
        return {level_, band_};
    }

private:
    unsigned rate_ = 0, averageQ4_ = 900 * 16, release_ = 0, dwell_ = 0;
    int32_t dc_ = 0, bass_ = 0, mid_ = 0;
    int32_t dcCoef_ = 0, bassCoef_ = 0, midCoef_ = 0;
    uint32_t envelope_[3] = {};
    uint8_t level_ = 0, band_ = 0, candidate_ = 0;
    bool open_ = false, liveMic_ = false;

    static unsigned gateFor(unsigned sensitivity) {
        static constexpr unsigned gates[] = {112, 64, 38};
        return gates[sensitivity];
    }

    int32_t coefficient(unsigned k) const {
        return int32_t((16384u * k + (rate_ + k) / 2) / (rate_ + k));
    }

    // Bilinear one-pole lowpass. Q14 coefficients and Q2 PCM (Q6 for DC)
    // keep the products inside signed 32-bit range down to 8 kHz.
    static int32_t lowpass(int32_t x, int32_t& state, int32_t k) {
        const int32_t delta = (x - state) * k / 16384;
        const int32_t y = state + delta;
        state = y + delta;
        return y;
    }

    static uint32_t magnitude(int32_t x) { return uint32_t(x < 0 ? -x : x); }

    void process(const int16_t* samples, unsigned n, unsigned sensitivity) {
        uint32_t energy[3] = {}, total = 0;
        int32_t lo = samples[0], hi = samples[0];
        for (unsigned i = 0; i < n; ++i) {
            const int32_t x = samples[i] * 4;
            const int32_t dc = lowpass(x * 16, dc_, dcCoef_) / 16;
            const int32_t bass = lowpass(x, bass_, bassCoef_);
            const int32_t mid = lowpass(x, mid_, midCoef_);
            energy[0] += magnitude(bass - dc);
            energy[1] += magnitude(mid - bass);
            energy[2] += magnitude(x - mid);
            total += magnitude(x - dc);
            if (samples[i] < lo) lo = samples[i];
            if (samples[i] > hi) hi = samples[i];
        }
        // Mean absolute PCM, with hysteresis and a guard against DC steps.
        const unsigned amplitude = total / (4 * n);
        // Low / medium / high affect both quiet sounds and beat response.
        const unsigned gate = gateFor(sensitivity);
        open_ = unsigned(hi - lo) >= gate * 3 / 2 &&
                amplitude >= (open_ ? gate * 2 / 3 : gate);
        // Smooth band strengths over ~10 ms, even for sub-cycle blocks.
        const unsigned window = rate_ / 100;
        for (unsigned i = 0; i < 3; ++i)
            envelope_[i] = (envelope_[i] * window + energy[i]) / (window + n);
        // Compare with recent loudness, not the running maximum. A sustained
        // loud note settles near the middle so the next beat still has room.
        // Use sample counts for ~240 ms attack / ~480 ms recovery.
        const unsigned floor = gate * (liveMic_ ? 2 : 4);
        const unsigned reference = averageQ4_ / 16;
        const unsigned input = open_ && amplitude > floor ? amplitude : floor;
        const unsigned history = input > reference ? rate_ / 4 : rate_ / 2;
        // Q4 times the longest 20 ms block fits in uint32_t.
        const unsigned distance = input * 16 > averageQ4_
            ? input * 16 - averageQ4_ : averageQ4_ - input * 16;
        const unsigned step = (distance * n + history / 2) / (history + n);
        if (input * 16 > averageQ4_) averageQ4_ += step;
        else averageQ4_ -= step;
        uint8_t target = 0;
        if (open_) {
            // Relative thresholds in percent. Reserve the last pixel for
            // transients well above the current background.
            static constexpr unsigned thresholds[3][4] = {
                {72, 110, 136, 210}, {55, 96, 110, 170}, {42, 88, 106, 145}
            };
            const unsigned* threshold = thresholds[sensitivity];
            const unsigned ref = reference > floor ? reference : floor;
            const unsigned p = amplitude * 100;
            target = uint8_t(1 + (p >= threshold[0] * ref) + (p >= threshold[1] * ref) +
                             (p >= threshold[2] * ref) + (p >= threshold[3] * ref));
            uint8_t best = envelope_[1] > envelope_[0] ? 1 : 0;
            if (envelope_[2] > envelope_[best]) best = 2;
            // Change colour only after a clear, persistent change of band.
            if (candidate_ != best) {
                candidate_ = best;
                dwell_ = 0;
            }
            if (best != band_ && envelope_[best] > envelope_[band_] + envelope_[band_] / 6) {
                dwell_ += n;
                if (!level_ || dwell_ >= rate_ / 25) band_ = best;
            } else {
                dwell_ = 0;
            }
        } else {
            dwell_ = 0;
        }
        // Attack on this block, then drop one pixel about every 50 ms.
        if (target >= level_) {
            level_ = target;
            release_ = 0;
        } else {
            release_ += n;
            if (release_ >= rate_ / 20) {
                --level_;
                release_ -= rate_ / 20;
            }
        }
    }
};

} // namespace MusicMeter
