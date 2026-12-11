#pragma once
#include <rack.hpp>
#include <functional>
#include <vector>
#include "PanelTheme.hpp"
#include "dsp/Common.hpp"

using namespace rack;

// Menu and patch side of the pack-wide oscillator drift (DSP in
// dsp/Drift.hpp). Like Surge XT's VCOs, the amount is a real Rack param that
// has no panel widget and is shown as a slider in the right-click menu:
// Rack then saves it in the patch, and Initialize resets it, by itself.

// The hidden "Oscillator drift" param, 0..100 %, default 0 (no drift).
// Left out of Randomize: randomizing a patch shouldn't detune it.
inline void configDriftParam(engine::Module* module, int paramId) {
    ParamQuantity* q = module->configParam(paramId, 0.f, 1.f, 0.f, "Oscillator drift", "%", 0.f, 100.f);
    q->description = "Slow random detune, per oscillator (right-click menu)";
    q->randomizeEnabled = false;
}

// A whole module saved before drift existed (patch, or a user preset of
// that time) loads with no drift, whatever the user's defaults for new
// modules. A partial preset (Lunar50Drone's factory chords: frequencies,
// ON and MOD only) keeps the current drift, like every other setting it
// leaves out. Told apart by the params array: a whole save lists every
// other param of the module. Call from the module's paramsFromJson()
// override, before Module::paramsFromJson().
inline void resetDriftBeforeParamsLoad(engine::Module* module, int paramId, json_t* paramsJ) {
    int numParams = (int)module->paramQuantities.size();
    std::vector<bool> seen(numParams, false);
    size_t index;
    json_t* paramJ;
    json_array_foreach(paramsJ, index, paramJ) {
        // Same id lookup as Module::paramsFromJson(), legacy keys included.
        json_t* idJ = json_object_get(paramJ, "id");
        if (!idJ) {
            idJ = json_object_get(paramJ, "paramId");
        }
        json_int_t id = idJ ? json_integer_value(idJ) : (json_int_t)index;
        if (id >= 0 && id < numParams) {
            seen[id] = true;
        }
    }
    if (seen[paramId]) {
        return; // saved with drift: Module::paramsFromJson() loads it
    }
    for (int id = 0; id < numParams; id++) {
        if (id != paramId && !seen[id]) {
            return; // partial preset: keep the current drift
        }
    }
    module->params[paramId].setValue(0.f);
}

// Menu slider bound to the drift param, with undo: Rack's ui::Slider
// changes the value without any history action (so the patch isn't even
// marked modified), unlike a knob. One undo step per drag or double-click.
struct DriftSlider : ui::Slider {
    float dragStartValue = 0.f;

    DriftSlider(ParamQuantity* q) {
        quantity = q;
        box.size.x = 200.f;
    }

    void pushChange(float oldValue) {
        ParamQuantity* q = static_cast<ParamQuantity*>(quantity);
        float newValue = q->getValue();
        if (oldValue == newValue) {
            return;
        }
        history::ParamChange* h = new history::ParamChange;
        h->name = "change oscillator drift";
        h->moduleId = q->module->id;
        h->paramId = q->paramId;
        h->oldValue = oldValue;
        h->newValue = newValue;
        APP->history->push(h);
    }

    void onDragStart(const DragStartEvent& e) override {
        dragStartValue = quantity->getValue();
        ui::Slider::onDragStart(e);
    }
    void onDragEnd(const DragEndEvent& e) override {
        ui::Slider::onDragEnd(e);
        pushChange(dragStartValue);
    }
    void onDoubleClick(const DoubleClickEvent& e) override {
        float oldValue = quantity->getValue();
        ui::Slider::onDoubleClick(e);
        pushChange(oldValue);
    }
};

// Which oscillators drift, for a module with several (Lunar50Drone): bit i
// = oscillator i + 1. Saved in the module's data as "driftOscMask"; absent
// (older patch, new module) = all of them.
inline int allDriftOscillators(int numOsc) {
    return (1 << numOsc) - 1;
}
inline void driftMaskToJson(json_t* rootJ, int mask) {
    json_object_set_new(rootJ, "driftOscMask", json_integer(mask));
}
inline int driftMaskFromJson(json_t* rootJ, int numOsc) {
    json_t* maskJ = json_object_get(rootJ, "driftOscMask");
    if (!maskJ) {
        return allDriftOscillators(numOsc);
    }
    // Masked like every other saved menu value (see ambient::clampIndex):
    // a corrupt or hand-edited patch can't set a bit for a missing oscillator.
    return (int)(json_integer_value(maskJ) & allDriftOscillators(numOsc));
}

// The drift amount travels with a module's own defaults ("Use these
// settings for new ..."), next to its dataToJson(): it's a param, so it
// isn't in dataToJson() itself.
inline void driftAmountToJson(json_t* rootJ, engine::Module* module, int paramId) {
    json_object_set_new(rootJ, "driftAmount", json_real(module->params[paramId].getValue()));
}
inline void driftAmountFromJson(json_t* rootJ, engine::Module* module, int paramId) {
    if (json_t* amountJ = json_object_get(rootJ, "driftAmount")) {
        module->params[paramId].setValue(clamp((float)json_number_value(amountJ), 0.f, 1.f));
    }
}

// "Apply these settings to all ...": copies the drift amount from one module
// to another, as part of that action's single undo step.
inline void applyDriftAmount(engine::Module* from, engine::Module* to, int paramId, history::ComplexAction* complexAction) {
    float oldValue = to->params[paramId].getValue();
    float newValue = from->params[paramId].getValue();
    if (oldValue == newValue) {
        return;
    }
    history::ParamChange* h = new history::ParamChange;
    h->name = "change oscillator drift";
    h->moduleId = to->id;
    h->paramId = paramId;
    h->oldValue = oldValue;
    h->newValue = newValue;
    complexAction->push(h);
    to->params[paramId].setValue(newValue);
}

// The "Oscillator drift" slider, plus for a module with several oscillators
// (numOsc > 1) a "Drift oscillators" submenu of checkboxes. getMask/applyMask
// read and set the module's mask (applyMask is also its undo/redo setter).
inline void appendDriftMenu(Menu* menu, engine::Module* module, int paramId, int numOsc = 1,
                            std::function<int()> getMask = nullptr,
                            std::function<void(engine::Module*, int)> applyMask = nullptr) {
    menu->addChild(new DriftSlider(module->paramQuantities[paramId]));
    if (numOsc <= 1 || !getMask || !applyMask) {
        return;
    }
    menu->addChild(createSubmenuItem("Drift oscillators", "", [=](Menu* sub) {
        for (int i = 0; i < numOsc; i++) {
            int bit = 1 << i;
            sub->addChild(createCheckMenuItem(string::f("Oscillator %d", i + 1), "",
                [=]() { return (getMask() & bit) != 0; },
                [=]() {
                    int oldMask = getMask();
                    int newMask = oldMask ^ bit;
                    pushIntFieldChange(module, "change drift oscillators", oldMask, newMask, applyMask);
                    applyMask(module, newMask);
                }
            ));
        }
    }));
}

// For a module whose only menu setting is the drift amount (LunarVCO,
// LunarPapaSrapa): its defaults for new modules are just {"driftAmount"}.
// Call from the constructor and onReset(), after the params are configured.
inline void applyDriftDefaults(engine::Module* module, const std::string& slug, int paramId) {
    if (json_t* defaultsJ = copyAmbientModuleDefaults(slug)) {
        driftAmountFromJson(defaultsJ, module, paramId);
        json_decref(defaultsJ);
    }
}

// The drift slider plus the two actions Lunar50Drone has, for such a
// module: "Apply these settings to all <slug> in the patch" (one undo step)
// and "Use these settings for new <slug>".
template <class TModule>
void appendDriftOnlySettingsMenu(Menu* menu, TModule* module, const std::string& slug, int paramId) {
    menu->addChild(new MenuSeparator);
    appendDriftMenu(menu, module, paramId);

    // A blank line, lighter than a separator, before the two actions.
    menu->addChild(createMenuLabel(""));
    menu->addChild(createMenuItem("Apply these settings to all " + slug + " in the patch", "",
        [=]() {
            history::ComplexAction* complexAction = new history::ComplexAction;
            complexAction->name = "apply " + slug + " settings to all";
            for (int64_t id : APP->engine->getModuleIds()) {
                TModule* other = dynamic_cast<TModule*>(APP->engine->getModule(id));
                if (!other || other == module) {
                    continue;
                }
                applyDriftAmount(module, other, paramId, complexAction);
            }
            if (complexAction->isEmpty()) {
                delete complexAction;
            } else {
                APP->history->push(complexAction);
            }
        }
    ));
    menu->addChild(createMenuItem("Use these settings for new " + slug, "",
        [=]() {
            json_t* rootJ = json_object();
            driftAmountToJson(rootJ, module, paramId);
            setAmbientModuleDefaults(slug, rootJ);
        }
    ));
}
