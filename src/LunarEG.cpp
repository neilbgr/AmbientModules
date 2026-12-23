#include "plugin.hpp"
#include "PanelTheme.hpp"
#include "dsp/ADSREnvelope.hpp"
#include "dsp/EnvelopeBank.hpp"

// LunarVCO's envelope section (ADSR, Self-generation, Hold) as a module of
// its own.
struct LunarEG : Module {
    enum ParamIds {
        ATTACK_PARAM,
        DECAY_PARAM,
        SUSTAIN_PARAM,
        RELEASE_PARAM,
        SELFGEN_PARAM,
        HOLD_PARAM,
        NUM_PARAMS
    };
    enum InputIds {
        GATE_INPUT,
        NUM_INPUTS
    };
    enum OutputIds {
        ENV_OUTPUT,
        NUM_OUTPUTS
    };
    enum LightIds {
        SELFGEN_LIGHT,
        HOLD_LIGHT,
        ENV_LIGHT,
        NUM_LIGHTS
    };

    EnvelopeBank<ADSREnvelope> envelopes;

    LunarEG() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        // Same ranges, defaults and ms readout as LunarVCO.
        const float displayBase = ADSREnvelope::MAX_TIME / ADSREnvelope::MIN_TIME;
        const float displayMultiplier = ADSREnvelope::MIN_TIME * 1000.f;
        configParam(ATTACK_PARAM, 0.f, 1.f, 0.4f, "Attack", " ms", displayBase, displayMultiplier);
        configParam(DECAY_PARAM, 0.f, 1.f, 0.2f, "Decay", " ms", displayBase, displayMultiplier);
        configParam(SUSTAIN_PARAM, 0.f, 1.f, 0.7f, "Sustain (depth in Self-generation)", "%", 0.f, 100.f);
        configParam(RELEASE_PARAM, 0.f, 1.f, 0.6f, "Release", " ms", displayBase, displayMultiplier);
        configSwitch(SELFGEN_PARAM, 0.f, 1.f, 0.f, "Self-generation (loops Attack/Release)", {"Off", "On (needs Gate/Hold to run)"});
        configSwitch(HOLD_PARAM, 0.f, 1.f, 0.f, "Hold (manual gate)", {"Off", "On"});
        configInput(GATE_INPUT, "Gate");
        configOutput(ENV_OUTPUT, "Envelope");
    }

    void process(const ProcessArgs& args) override {
        int channels = std::max(inputs[GATE_INPUT].getChannels(), 1);
        bool hold = params[HOLD_PARAM].getValue() > 0.f;
        bool selfGen = params[SELFGEN_PARAM].getValue() > 0.f;
        float sustain = params[SUSTAIN_PARAM].getValue();
        // The knobs are shared by every channel: one lambda each per sample.
        float attackLambda = ADSREnvelope::lambdaFromKnob(params[ATTACK_PARAM].getValue());
        float decayLambda = ADSREnvelope::lambdaFromKnob(params[DECAY_PARAM].getValue());
        float releaseLambda = ADSREnvelope::lambdaFromKnob(params[RELEASE_PARAM].getValue());

        envelopes.setChannels(channels);

        float maxEnvValue = 0.f;
        for (int c = 0; c < channels; c++) {
            bool gate = envelopes.processGate(c, inputs[GATE_INPUT].getPolyVoltage(c), hold);
            float envValue = envelopes.env[c].process(args.sampleTime, gate, selfGen, attackLambda, decayLambda, sustain, releaseLambda);
            outputs[ENV_OUTPUT].setVoltage(envValue * 10.f, c);
            maxEnvValue = std::max(maxEnvValue, envValue);
        }
        outputs[ENV_OUTPUT].setChannels(channels);

        lights[SELFGEN_LIGHT].setBrightness(selfGen ? 1.f : 0.f);
        lights[HOLD_LIGHT].setBrightness(hold ? 1.f : 0.f);
        lights[ENV_LIGHT].setBrightness(maxEnvValue);
    }
};

struct LunarEGWidget : ModuleWidget {
    int appliedTheme = -1;

    LunarEGWidget(LunarEG* module) {
        setModule(module);
        syncPanelTheme(this, "LunarEG", appliedTheme);

        // One centered screw at each end, like Blank at this width.
        const float screwX = (box.size.x - RACK_GRID_WIDTH) / 2.f;
        addChild(createWidget<ThemedScrew>(Vec(screwX, 0)));
        addChild(createWidget<ThemedScrew>(Vec(screwX, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        const float x = 7.62f;

        addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, 21.91760f)), module, LunarEG::ATTACK_PARAM));
        addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, 32.62898f)), module, LunarEG::DECAY_PARAM));
        addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, 43.34036f)), module, LunarEG::SUSTAIN_PARAM));
        addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, 54.05175f)), module, LunarEG::RELEASE_PARAM));

        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(x, 69.19978f)), module, LunarEG::SELFGEN_PARAM, LunarEG::SELFGEN_LIGHT));

        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(x, 84.26648f)), module, LunarEG::GATE_INPUT));
        addChild(createLightCentered<MediumLight<YellowLight>>(mm2px(Vec(11.f, 89.63118f)), module, LunarEG::ENV_LIGHT));
        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(x, 94.97223f)), module, LunarEG::HOLD_PARAM, LunarEG::HOLD_LIGHT));

        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x, 112.88505f)), module, LunarEG::ENV_OUTPUT));
    }

    void step() override {
        syncPanelTheme(this, "LunarEG", appliedTheme);
        ModuleWidget::step();
    }

    void appendContextMenu(Menu* menu) override {
        appendAmbientThemeMenu(menu);
    }
};

Model* modelLunarEG = createModel<LunarEG, LunarEGWidget>("LunarEG");
