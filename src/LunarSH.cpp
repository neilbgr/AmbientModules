#include "plugin.hpp"
#include "PanelTheme.hpp"
#include "dsp/Common.hpp"
#include "dsp/SampleHold.hpp"

// LunarPapaSrapa's sample & hold section as a module of its own.
struct LunarSH : Module {
    enum ParamIds {
        HOLD_PARAM,
        NUM_PARAMS
    };
    enum InputIds {
        SIGNAL_INPUT,
        CLOCK_INPUT,
        NUM_INPUTS
    };
    enum OutputIds {
        SH_OUTPUT,
        NUM_OUTPUTS
    };
    enum LightIds {
        HOLD_LIGHT,
        ENUMS(CHANNEL_LIGHTS, PORT_MAX_CHANNELS),
        NUM_LIGHTS
    };

    SampleHoldBank sampleHold;
    dsp::BooleanTrigger holdTrigger;
    dsp::ClockDivider lightDivider;
    // 0 = Auto (follows the cables), else 1..16: see SampleHoldBank::channelCount().
    int noiseChannels = 0;

    LunarSH() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        configButton(HOLD_PARAM, "Hold (samples a new value)");
        configInput(SIGNAL_INPUT, "Signal (normalled to internal noise; connect to override)");
        configInput(CLOCK_INPUT, "Clock");
        configOutput(SH_OUTPUT, "Sample & hold");
        for (int c = 0; c < PORT_MAX_CHANNELS; c++) {
            configLight(CHANNEL_LIGHTS + c, string::f("Channel %d", c + 1));
        }
        lightDivider.setDivision(64);
    }

    void onReset(const ResetEvent& e) override {
        Module::onReset(e);
        noiseChannels = 0;
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "noiseChannels", json_integer(noiseChannels));
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        json_t* noiseChannelsJ = json_object_get(rootJ, "noiseChannels");
        // Clamped: indexes the per-channel arrays in process().
        noiseChannels = noiseChannelsJ
            ? ambient::clampIndex(json_integer_value(noiseChannelsJ), PORT_MAX_CHANNELS + 1)
            : 0;
    }

    void process(const ProcessArgs& args) override {
        // Momentary: samples once when pressed, lit until released.
        bool holdPressed = params[HOLD_PARAM].getValue() > 0.f;
        sampleHold.process(inputs[SIGNAL_INPUT], inputs[CLOCK_INPUT], outputs[SH_OUTPUT], noiseChannels,
                           holdTrigger.process(holdPressed));
        lights[HOLD_LIGHT].setBrightness(holdPressed ? 1.f : 0.f);
        if (lightDivider.process()) {
            // Not the output's own count: it is 0 while no cable is patched.
            int channels = SampleHoldBank::channelCount(inputs[SIGNAL_INPUT], inputs[CLOCK_INPUT], noiseChannels);
            for (int c = 0; c < PORT_MAX_CHANNELS; c++) {
                // Channels in use stay visible even when their value is close to 0V.
                lights[CHANNEL_LIGHTS + c].setBrightness(
                    c < channels ? std::max(sampleHold.brightness(c), 0.15f) : 0.f);
            }
        }
    }
};

// One LED per channel, scattered over the panel art.
template <typename TLight>
static TLight* createChannelLight(float x, float y, NVGcolor color, Module* module, int channel) {
    TLight* light = createLightCentered<TLight>(mm2px(Vec(x, y)), module, LunarSH::CHANNEL_LIGHTS + channel);
    light->addBaseColor(color);
    return light;
}

struct LunarSHWidget : ModuleWidget {
    int appliedTheme = -1;

    LunarSHWidget(LunarSH* module) {
        setModule(module);
        syncPanelTheme(this, "LunarSH", appliedTheme);

        // One centered screw at each end, like Blank at this width.
        const float screwX = (box.size.x - RACK_GRID_WIDTH) / 2.f;
        addChild(createWidget<ThemedScrew>(Vec(screwX, 0)));
        addChild(createWidget<ThemedScrew>(Vec(screwX, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        const float x = 7.62f;
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(x, 21.295f)), module, LunarSH::SIGNAL_INPUT));
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(x, 84.26649f)), module, LunarSH::CLOCK_INPUT));
        // Largest first, so that a mono patch lights a big one. Colors are spread
        // so that neighbors differ, as do the first 7 channels.
        addChild(createChannelLight<LargeLight<GrayModuleLightWidget>>(9.0130f, 52.0188f, SCHEME_CYAN, module, 0));
        addChild(createChannelLight<LargeLight<GrayModuleLightWidget>>(12.1226f, 68.5350f, SCHEME_BLUE, module, 1));
        addChild(createChannelLight<LargeLight<GrayModuleLightWidget>>(4.2238f, 62.9291f, SCHEME_YELLOW, module, 2));
        addChild(createChannelLight<MediumLight<GrayModuleLightWidget>>(4.3712f, 49.9196f, SCHEME_PURPLE, module, 3));
        addChild(createChannelLight<MediumLight<GrayModuleLightWidget>>(12.3440f, 59.3437f, SCHEME_RED, module, 4));
        addChild(createChannelLight<MediumLight<GrayModuleLightWidget>>(9.2949f, 62.5743f, SCHEME_GREEN, module, 5));
        addChild(createChannelLight<MediumLight<GrayModuleLightWidget>>(3.1967f, 54.3493f, SCHEME_ORANGE, module, 6));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(9.5917f, 56.8121f, SCHEME_PURPLE, module, 7));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(4.4009f, 67.5205f, SCHEME_RED, module, 8));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(3.8927f, 59.1353f, SCHEME_RED, module, 9));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(7.7442f, 71.0838f, SCHEME_ORANGE, module, 10));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(13.0769f, 47.7536f, SCHEME_BLUE, module, 11));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(13.1019f, 53.0788f, SCHEME_GREEN, module, 12));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(8.0064f, 66.6730f, SCHEME_CYAN, module, 13));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(2.4299f, 71.7730f, SCHEME_YELLOW, module, 14));
        addChild(createChannelLight<SmallLight<GrayModuleLightWidget>>(5.6651f, 55.7324f, SCHEME_BLUE, module, 15));
        // Same place as LunarEG's HOLD.
        addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(x, 94.97223f)), module, LunarSH::HOLD_PARAM, LunarSH::HOLD_LIGHT));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x, 112.88505f)), module, LunarSH::SH_OUTPUT));
    }

    void step() override {
        syncPanelTheme(this, "LunarSH", appliedTheme);
        ModuleWidget::step();
    }

    void appendContextMenu(Menu* menu) override {
        LunarSH* module = dynamic_cast<LunarSH*>(this->module);
        assert(module);

        appendAmbientThemeMenu(menu);

        std::vector<std::string> labels = {"Auto (follows the cables)"};
        for (int c = 1; c <= PORT_MAX_CHANNELS; c++) {
            labels.push_back(string::f("%d", c));
        }
        menu->addChild(new MenuSeparator);
        menu->addChild(createIndexSubmenuItem("Noise channels", labels,
            [=]() { return module->noiseChannels; },
            [=](int index) {
                pushIntFieldChange(module, "change noise channels", module->noiseChannels, index,
                    [](engine::Module* m, int v) { dynamic_cast<LunarSH*>(m)->noiseChannels = v; });
                module->noiseChannels = index;
            }
        ));
    }
};

Model* modelLunarSH = createModel<LunarSH, LunarSHWidget>("LunarSH");
