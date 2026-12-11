#pragma once
#include <rack.hpp>
#include <cmath>
#include <cstdint>
#include "Common.hpp"

using namespace rack;

// Oscillator drift: a slow, smooth, random pitch offset per oscillator, like
// an analog oscillator wandering around its tuning. Shared by every audio
// oscillator of the pack (Lunar50Drone, LunarVCO, LunarPapaSrapa); the menu
// side lives in DriftMenu.hpp. Pure DSP, no Module/param dependency.
//
// Modelled on Surge XT's DriftLFO (surge/src/common/dsp/oscillators/
// OscillatorCommonFunctions.h): uniform white noise through a very slow
// low-pass, normalized to a fixed RMS, scaled by a 0..100 % amount. Same
// scale as Surge at 100 % (see FULL_SCALE_OCTAVES), with three changes:
// - two one-pole stages instead of one, for a smoother wander (no fine
//   jitter riding on the slow motion);
// - the cutoff is in Hz, so the speed doesn't change with the sample rate
//   (Surge's coefficient is per block, so its drift runs twice as fast at
//   96 kHz as at 48 kHz);
// - a per-instance xorshift32 instead of the global, non-thread-safe rand().
namespace ambient {

// One drifting offset, unit RMS (before the amount is applied).
struct DriftSource {
    uint32_t rng = 1u; // xorshift32: must never be 0 (it would stay stuck at 0)
    float s1 = 0.f;
    float s2 = 0.f;

    // Uniform white noise in [-1, 1), variance 1/3.
    float noise() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (float)(int32_t)rng / 2147483648.f;
    }

    // coef: one-pole coefficient of each stage. norm: 1 / stationary RMS of
    // the two-stage output for that coef (see DriftBank::updateCoefs()).
    float next(float coef, float norm) {
        s1 += (noise() - s1) * coef;
        s2 += (s1 - s2) * coef;
        return s2 * norm;
    }
};

// N independent drift sources, stepped every DIVISION samples (control
// rate: the motion is far below 1 Hz, and one step moves the pitch by a
// tiny fraction of a cent, so no zipper noise). The owner adds octaves[i]
// to the pitch of oscillator i.
template <int N>
struct DriftBank {
    static constexpr int DIVISION = 16; // same control rate as the oscillator LEDs
    // Surge's drift low-pass: coefficient 1e-5 once per 8-sample block, i.e.
    // a -3 dB cutoff of 1e-5 * 48000 / 8 / (2 pi) = 0.0095 Hz at 48 kHz.
    // Two identical poles are -3 dB at 0.6436 x their own cutoff
    // (sqrt(sqrt(2) - 1)), so each stage sits at 0.0095 / 0.6436 = 0.0148 Hz
    // for the same overall bandwidth.
    static constexpr float CUTOFF_HZ = 0.0148f;
    // Surge at 100 %: its normalized noise has variance 1 / (3 (2 - a)) ~ 1/6,
    // i.e. 0.408 semitone RMS (its drift is added in semitones).
    static constexpr float FULL_SCALE_OCTAVES = 0.408248f / 12.f;
    // Glide of the amount (and of Lunar50Drone's per-oscillator on/off):
    // the offset can be +-80 cents, so turning drift on or off, or moving
    // the slider, eases the pitch over a few seconds instead of swooping.
    static constexpr float GLIDE_TAU = 1.f;

    DriftSource src[N];
    float octaves[N] = {};

    int counter = 0;
    float amountSmoothed = 0.f;
    float cachedSampleTime = -1.f;
    float coef = 0.f;
    float norm = 0.f;
    float glideCoef = 0.f;
    // true on the samples where process() updated octaves[] (every
    // DIVISION samples while running): an owner deriving its own values
    // from octaves[] only needs to redo them then.
    bool stepped = false;
    // The filters start from a random point of their steady state (see
    // prime()), not from 0: otherwise every load would start perfectly in
    // tune and take ~30-60 s to reach the drift the slider asks for.
    bool primed = false;

    // Different seed per instance (the owner passes random::u32()), so two
    // modules never drift in step. Spread over the sources with SplitMix32.
    void seed(uint32_t seedValue) {
        for (int i = 0; i < N; i++) {
            uint32_t z = seedValue + 0x9E3779B9u * (uint32_t)(i + 1);
            z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
            z = (z ^ (z >> 13)) * 0xC2B2AE35u;
            z ^= z >> 16;
            src[i].rng = z ? z : 1u;
        }
    }

    // Exact stationary variance of two cascaded one-poles y += (x - y) a,
    // b = 1 - a, on white noise of variance 1/3: impulse response
    // a^2 (n + 1) b^n, whose energy is a^4 (1 + b^2) / (1 - b^2)^3.
    static float unitNorm(float a) {
        double b2 = (1.0 - a) * (1.0 - a);
        double variance = (1.0 / 3.0) * std::pow((double)a, 4.0) * (1.0 + b2) / std::pow(1.0 - b2, 3.0);
        return (float)(1.0 / std::sqrt(variance));
    }

    void updateCoefs(float sampleTime) {
        cachedSampleTime = sampleTime;
        float controlTime = sampleTime * DIVISION;
        coef = onePoleCoef(controlTime, 1.f / (2.f * (float)M_PI * CUTOFF_HZ));
        norm = unitNorm(coef);
        glideCoef = onePoleCoef(controlTime, GLIDE_TAU);
        if (!primed) {
            prime();
        }
    }

    // Both stages set to one random draw of unit RMS once normalized (sum
    // of 4 uniforms: near-Gaussian, variance 4/3, scaled to 1). Exact for
    // the output stage; the first stage's own spread is close enough, and
    // the true steady state takes over within seconds.
    void prime() {
        primed = true;
        for (int i = 0; i < N; i++) {
            float g = (src[i].noise() + src[i].noise() + src[i].noise() + src[i].noise()) * 0.8660254f;
            src[i].s1 = g / norm;
            src[i].s2 = g / norm;
        }
    }

    // false while off (amount 0 and the glide settled): the owner then
    // leaves octaves[] out of its pitch sum entirely, so its output is
    // bit-identical to a build without drift (adding 0.f isn't always, with
    // -funsafe-math-optimizations reassociating the sum).
    bool isRunning() const {
        return amountSmoothed > 0.f;
    }

    // Call every sample. amount: 0..1 (the menu's 0..100 %). count: sources
    // in use (e.g. channels x oscillators), the rest keep their state.
    // At amount 0 (once the glide has settled) nothing is computed and
    // octaves[] is exactly 0, so the oscillators sound as without drift.
    void process(float sampleTime, float amount, int count = N) {
        stepped = false;
        if (++counter < DIVISION) {
            return;
        }
        counter = 0;
        if (amount <= 0.f && amountSmoothed == 0.f) {
            return;
        }
        if (sampleTime != cachedSampleTime) {
            updateCoefs(sampleTime);
        }
        amountSmoothed += (amount - amountSmoothed) * glideCoef;
        if (std::fabs(amount - amountSmoothed) < 1e-5f) {
            amountSmoothed = amount;
        }
        if (amountSmoothed <= 0.f) {
            amountSmoothed = 0.f;
            for (int i = 0; i < N; i++) {
                octaves[i] = 0.f;
            }
            stepped = true;
            return;
        }
        float scale = amountSmoothed * FULL_SCALE_OCTAVES;
        for (int i = 0; i < count; i++) {
            octaves[i] = src[i].next(coef, norm) * scale;
        }
        stepped = true;
    }
};

} // namespace ambient
