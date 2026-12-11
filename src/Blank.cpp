#include "plugin.hpp"
#include "PanelTheme.hpp"

// Blank: an empty panel, resizable from 3 to 32 HP by dragging either edge.
// The theme's SVG (3 HP: background, logo, vertical "Ambient Modules")
// stays centered; the rest of the width is filled with that SVG's own
// background color, read from its first shape, so a panel color change in
// the SVG is followed with nothing to update here.
struct Blank : Module {
    static const int MIN_WIDTH = 3;  // HP, the SVG's own width: never cropped
    static const int MAX_WIDTH = 32;
    static const int DEFAULT_WIDTH = 3;
    // Read and written by the widget only (UI thread), saved in the patch.
    int width = DEFAULT_WIDTH;

    Blank() {
        config(0, 0, 0, 0);
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "width", json_integer(width));
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        // Absent (patch saved before Blank was resizable): the old 3 HP.
        json_t* widthJ = json_object_get(rootJ, "width");
        width = widthJ ? clamp((int)json_integer_value(widthJ), MIN_WIDTH, MAX_WIDTH) : DEFAULT_WIDTH;
    }
};

// One undo step per resize: the width and, for the left edge, the position.
struct BlankResizeAction : history::ModuleAction {
    int oldWidth = 0;
    int newWidth = 0;
    float oldX = 0.f;
    float newX = 0.f;

    void apply(int width, float x) {
        Blank* blank = dynamic_cast<Blank*>(APP->engine->getModule(moduleId));
        app::ModuleWidget* mw = APP->scene->rack->getModule(moduleId);
        if (!blank || !mw) {
            return;
        }
        blank->width = width;
        mw->box.size.x = width * RACK_GRID_WIDTH;
        mw->box.pos.x = x;
    }
    void undo() override {
        apply(oldWidth, oldX);
    }
    void redo() override {
        apply(newWidth, newX);
    }
};

// Grip on the left or right edge (same idea as Cardinal's TextEditor):
// dragging snaps to whole HP, and Rack refuses a size that would overlap a
// neighbour.
struct BlankResizeHandle : OpaqueWidget {
    Blank* module;
    app::ModuleWidget* widget;
    bool right;
    Vec dragPos;
    Rect originalBox;
    int originalWidth = 0;

    BlankResizeHandle(Blank* module, app::ModuleWidget* widget, bool right)
        : module(module), widget(widget), right(right) {
        box.size = Vec(RACK_GRID_WIDTH * 0.5f, RACK_GRID_HEIGHT);
    }

    void onDragStart(const DragStartEvent& e) override {
        if (e.button != GLFW_MOUSE_BUTTON_LEFT) {
            return;
        }
        dragPos = APP->scene->rack->getMousePos();
        originalBox = widget->box;
        originalWidth = module->width;
    }

    void onDragMove(const DragMoveEvent& e) override {
        float deltaX = APP->scene->rack->getMousePos().x - dragPos.x;
        int hp = (int)std::round((originalBox.size.x + (right ? deltaX : -deltaX)) / RACK_GRID_WIDTH);
        hp = clamp(hp, Blank::MIN_WIDTH, Blank::MAX_WIDTH);

        Rect newBox = originalBox;
        newBox.size.x = hp * RACK_GRID_WIDTH;
        if (!right) {
            newBox.pos.x = originalBox.pos.x + originalBox.size.x - newBox.size.x;
        }
        Rect oldBox = widget->box;
        widget->box = newBox;
        if (!APP->scene->rack->requestModulePos(widget, newBox.pos)) {
            widget->box = oldBox;
        }
        module->width = (int)std::round(widget->box.size.x / RACK_GRID_WIDTH);
    }

    void onDragEnd(const DragEndEvent& e) override {
        if (e.button != GLFW_MOUSE_BUTTON_LEFT || module->width == originalWidth) {
            return;
        }
        BlankResizeAction* h = new BlankResizeAction;
        h->name = "resize Blank";
        h->moduleId = module->id;
        h->oldWidth = originalWidth;
        h->newWidth = module->width;
        h->oldX = originalBox.pos.x;
        h->newX = widget->box.pos.x;
        APP->history->push(h);
    }

    // Two faint vertical lines, like Cardinal's TextEditor grip.
    void draw(const DrawArgs& args) override {
        for (float x = 2.5f; x <= 5.f; x += 2.5f) {
            nvgBeginPath(args.vg);
            nvgMoveTo(args.vg, x + 0.5f, 15.f);
            nvgLineTo(args.vg, x + 0.5f, box.size.y - 15.f);
            nvgStrokeWidth(args.vg, 1.f);
            nvgStrokeColor(args.vg, nvgRGBAf(0.5f, 0.5f, 0.5f, 0.35f));
            nvgStroke(args.vg);
        }
    }
};

struct BlankWidget : ModuleWidget {
    // Corner screws from this width on, centered ones below it.
    static const int CORNER_SCREWS_WIDTH = 6;

    int appliedTheme = -1;
    NVGcolor backgroundColor = nvgRGB(0, 0, 0);
    // The theme SVG, cached in a framebuffer like Rack's own SvgPanel.
    widget::FramebufferWidget* svgFb;
    widget::SvgWidget* svgWidget;
    app::PanelBorder* panelBorder;
    BlankResizeHandle* leftHandle = nullptr;
    BlankResizeHandle* rightHandle = nullptr;
    Widget* screws[4];

    BlankWidget(Blank* module) {
        setModule(module);
        box.size = Vec(Blank::DEFAULT_WIDTH * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

        svgFb = new widget::FramebufferWidget;
        addChild(svgFb);
        svgWidget = new widget::SvgWidget;
        svgFb->addChild(svgWidget);
        panelBorder = new app::PanelBorder;
        addChild(panelBorder);

        for (int i = 0; i < 4; i++) {
            screws[i] = createWidget<ThemedScrew>(Vec(0, 0));
            addChild(screws[i]);
        }

        // Not in the module browser's preview (no module).
        if (module) {
            leftHandle = new BlankResizeHandle(module, this, false);
            addChild(leftHandle);
            rightHandle = new BlankResizeHandle(module, this, true);
            addChild(rightHandle);
        }

        syncTheme();
        layout();
    }

    // Own theme handling instead of syncPanelTheme(): setPanel() would
    // force the box to the SVG's 3 HP.
    void syncTheme() {
        if (ambientTheme == appliedTheme) {
            return;
        }
        appliedTheme = ambientTheme;
        std::shared_ptr<window::Svg> svg = APP->window->loadSvg(asset::plugin(pluginInstance, panelThemePath("Blank", ambientTheme)));
        svgWidget->setSvg(svg);
        svgFb->box.size = svgWidget->box.size;
        svgFb->setDirty();
        // nanosvg packs colors as 0xAABBGGRR; the first shape is the
        // background rect.
        if (svg && svg->handle && svg->handle->shapes) {
            unsigned int c = svg->handle->shapes->fill.color;
            backgroundColor = nvgRGB(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff);
        }
    }

    void layout() {
        int hp = module ? dynamic_cast<Blank*>(module)->width : Blank::DEFAULT_WIDTH;
        box.size.x = hp * RACK_GRID_WIDTH;
        svgFb->box.pos.x = std::round((box.size.x - svgFb->box.size.x) / 2.f);
        panelBorder->box.size = box.size;
        if (rightHandle) {
            rightHandle->box.pos.x = box.size.x - rightHandle->box.size.x;
        }

        float bottom = RACK_GRID_HEIGHT - RACK_GRID_WIDTH;
        if (hp >= CORNER_SCREWS_WIDTH) {
            screws[0]->box.pos = Vec(RACK_GRID_WIDTH, 0);
            screws[1]->box.pos = Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0);
            screws[2]->box.pos = Vec(RACK_GRID_WIDTH, bottom);
            screws[3]->box.pos = Vec(box.size.x - 2 * RACK_GRID_WIDTH, bottom);
            screws[1]->visible = true;
            screws[3]->visible = true;
        } else {
            float center = box.size.x / 2 - RACK_GRID_WIDTH / 2;
            screws[0]->box.pos = Vec(center, 0);
            screws[2]->box.pos = Vec(center, bottom);
            screws[1]->visible = false;
            screws[3]->visible = false;
        }
    }

    void step() override {
        syncTheme();
        layout();
        ModuleWidget::step();
    }

    void draw(const DrawArgs& args) override {
        nvgBeginPath(args.vg);
        nvgRect(args.vg, 0.f, 0.f, box.size.x, box.size.y);
        nvgFillColor(args.vg, backgroundColor);
        nvgFill(args.vg);
        ModuleWidget::draw(args);
    }

    void appendContextMenu(Menu* menu) override {
        appendAmbientThemeMenu(menu);
    }
};

Model* modelBlank = createModel<Blank, BlankWidget>("Blank");
