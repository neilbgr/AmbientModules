#include "plugin.hpp"
#include "PanelTheme.hpp"

Plugin *pluginInstance;

void init(Plugin *p) {
    pluginInstance = p;
    loadAmbientSettings();
    p->addModel(modelBlank);
    p->addModel(modelLunar50Drone);
    p->addModel(modelLunarLFO);
    p->addModel(modelLunarVCO);
    p->addModel(modelLunarPapaSrapa);
    p->addModel(modelLunarSequencer);
    p->addModel(modelLunarJoystick);
    p->addModel(modelLunarMixer);
    p->addModel(modelLunarPads);
    p->addModel(modelLunarDetector);
    p->addModel(modelLunarFilter);
    p->addModel(modelLunarSH);
    p->addModel(modelLunarEG);
}
