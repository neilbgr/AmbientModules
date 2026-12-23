#pragma once
#include <rack.hpp>
#include "PapaSrapaCore.hpp"

using namespace rack;

// Polyphonic sample & hold shared by LunarPapaSrapa's S&H section and the
// standalone LunarSH. Each channel has its own trigger, held value and noise
// generator. With no signal patched, a clock edge samples white noise
// instead, as on the hardware (manual p.8: the voice's white noise is fed to
// the S&H through its IN jack).
struct SampleHoldBank {
    static constexpr float NOISE_VOLTAGE = 5.f; // hardware S&H range: -5V..+5V
    // Low threshold 0.1V, not Rack's default of exactly 0V: a clock resting
    // slightly above 0V must still re-arm (same as LunarSequencer).
    static constexpr float CLOCK_LOW = 0.1f;
    static constexpr float CLOCK_HIGH = 1.f;

    dsp::SchmittTrigger clockTrigger[PORT_MAX_CHANNELS];
    float value[PORT_MAX_CHANNELS] = {}; // held voltages
    uint32_t noiseState[PORT_MAX_CHANNELS];

    // Seeded from Rack's global RNG, differently per channel: neither the
    // channels nor two instances of a module share the same sequence.
    SampleHoldBank() {
        for (int c = 0; c < PORT_MAX_CHANNELS; c++) {
            // xorshift32 must never be seeded with 0 (it would stay stuck at 0).
            noiseState[c] = random::u32() | 1u;
        }
    }

    // noiseChannels > 0 sets how many noise values a mono clock samples at
    // once. Ignored when a signal is patched or the clock is polyphonic: the
    // cables then give the channel count, as they do with noiseChannels 0.
    static int channelCount(engine::Input& signal, engine::Input& clock, int noiseChannels) {
        if (noiseChannels > 0 && !signal.isConnected() && !clock.isPolyphonic()) {
            return noiseChannels;
        }
        return std::max(std::max(signal.getChannels(), clock.getChannels()), 1);
    }

    // sampleNow samples every channel on this call, like a clock edge on all of
    // them: the caller passes a one-sample trigger, not a level.
    void process(engine::Input& signal, engine::Input& clock, engine::Output& out, int noiseChannels = 0,
                 bool sampleNow = false) {
        bool signalConnected = signal.isConnected();
        int channels = channelCount(signal, clock, noiseChannels);
        for (int c = 0; c < channels; c++) {
            // Always processed, so the clock's state stays right when sampleNow is set.
            bool clocked = clockTrigger[c].process(clock.getPolyVoltage(c), CLOCK_LOW, CLOCK_HIGH);
            if (clocked || sampleNow) {
                value[c] = signalConnected ? signal.getPolyVoltage(c)
                                           : PapaSrapaCore::nextNoise(noiseState[c]) * NOISE_VOLTAGE;
            }
            out.setVoltage(value[c], c);
        }
        out.setChannels(channels);
    }

    // LED brightness of a channel: magnitude of its held value.
    float brightness(int c = 0) const {
        return clamp(std::fabs(value[c]) / NOISE_VOLTAGE, 0.f, 1.f);
    }
};
