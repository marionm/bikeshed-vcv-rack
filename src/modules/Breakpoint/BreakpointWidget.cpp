#include "Breakpoint.hpp"
#include "ParamQuantities.hpp"
#include "BufferBars.hpp"
#include "Bikeshed.hpp"
#include "components/Knob.hpp"

using namespace bikeshed;
using namespace bikeshed::breakpoint;
using namespace rack;

namespace {

struct BreakpointDelayKnob : MediumKnob<false, true> {
  void step() override {
    auto* quantity = static_cast<DelayQuantity*>(getParamQuantity());
    if (quantity) {
      quantity->snapEnabled = quantity->isClockConnected();
      quantity->smoothEnabled = smooth && !quantity->snapEnabled;
    }
    MediumKnob::step();
  }
};

struct BreakpointWidget : app::ModuleWidget {
  BreakpointWidget(Module* module) {
    setModule(module);
    setPanel(createPanel(asset::plugin(pluginInstance, "res/modules/EntropyPool.svg")));
    auto* bufferBars = createWidget<BufferBars>(mm2px(Vec(12.74f, 28.f)));
    bufferBars->box.size = mm2px(Vec(132.f, 16.f));
    bufferBars->module = static_cast<Breakpoint*>(module);
    addChild(bufferBars);

    float x = 62.74;
    float y = 82;
    float d = 16;
    addParam(createParamCentered<BreakpointDelayKnob>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::DELAY_PARAM));
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::MIX_PARAM));
    auto* speedKnob = createParamCentered<MediumKnob<false, false>>(mm2px(Vec(x + d * 2, y)), module, Breakpoint::SPEED_PARAM);
    speedKnob->addPip(rescale(getDialPositionFromSpeed(-1.f), -1.f, 1.f, 0.f, 1.f));
    speedKnob->addPip(rescale(getDialPositionFromSpeed(1.f), -1.f, 1.f, 0.f, 1.f));
    addParam(speedKnob);
    addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(x + d * 3, y)), module, Breakpoint::MASK_PARAM, Breakpoint::MASK_LIGHT));
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(x + d * 4, y)), module, Breakpoint::FEEDBACK_PARAM));

    x = 67.74;
    y = 94.5;
    d = 11;
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::SPEED_CV_PARAM));
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(x + d * 3, y)), module, Breakpoint::FEEDBACK_CV_PARAM));

    x = 111.74;
    addChild(createLightCentered<MediumLight<GreenLight>>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::TRIGGER_DEBUG_LIGHT));
    addChild(createLightCentered<MediumLight<GreenLight>>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::PLAYING_DEBUG_LIGHT));
    addChild(createLightCentered<MediumLight<GreenLight>>(mm2px(Vec(x + d * 2, y)), module, Breakpoint::STOPPED_DEBUG_LIGHT));

    x = 12.74;
    y = 113.115; // Lines up with many VCV plugins
    d = 11;
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::AUDIO_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::CLOCK_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 2, y)), module, Breakpoint::SYNC_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 3, y)), module, Breakpoint::RESET_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 4, y)), module, Breakpoint::SPEED_CV_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(x + d * 5, y)), module, Breakpoint::FEEDBACK_CV_INPUT));

    x = 111.74;
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::MIX_OUTPUT));
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::WET_OUTPUT));

  }
  void appendContextMenu(ui::Menu* menu) override {
    ModuleWidget::appendContextMenu(menu);
    auto* breakpoint = getModule<Breakpoint>();
    if (!breakpoint) {
      return;
    }
    menu->addChild(createBoolMenuItem("Pitch correction", "",
      [breakpoint]() { return breakpoint->getPitchCorrectionEnabled(); },
      [breakpoint](bool enabled) { breakpoint->setPitchCorrectionEnabled(enabled); }));
    menu->addChild(createBoolMenuItem("Realtime varispeed", "",
      [breakpoint]() { return breakpoint->getVarispeedEnabled(); },
      [breakpoint](bool enabled) { breakpoint->setVarispeedEnabled(enabled); }));
  }
};

} // namespace

Model* breakpointModel = createModel<Breakpoint, BreakpointWidget>("Breakpoint");
