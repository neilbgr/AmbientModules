#pragma once
#include <rack.hpp>

using namespace rack;

// One envelope and one gate detector per poly channel, shared by every
// module with a Gate input and a Hold switch. Envelope is AREnvelope or
// ADSREnvelope.
template <typename Envelope>
struct EnvelopeBank {
    // Low threshold 0.1V, not Rack's default of exactly 0V: a gate resting
    // slightly above 0V must still close (same as LunarSequencer).
    static constexpr float GATE_LOW = 0.1f;
    static constexpr float GATE_HIGH = 1.f;

    Envelope env[PORT_MAX_CHANNELS];
    dsp::SchmittTrigger gateTrigger[PORT_MAX_CHANNELS];
    int lastChannels = 1;

    // Call once per sample, before the per-channel loop. Channels that
    // disappeared (e.g. poly cable unplugged mid-chord) restart from zero:
    // left frozen, they would come back as ghost release tails.
    void setChannels(int channels) {
        for (int c = channels; c < lastChannels; c++) {
            env[c] = Envelope();
            gateTrigger[c].reset();
        }
        lastChannels = channels;
    }

    // Combined gate of a channel: Hold, or the Gate input (0V if unpatched).
    bool processGate(int c, float gateVoltage, bool hold) {
        gateTrigger[c].process(gateVoltage, GATE_LOW, GATE_HIGH);
        return hold || gateTrigger[c].isHigh();
    }
};
