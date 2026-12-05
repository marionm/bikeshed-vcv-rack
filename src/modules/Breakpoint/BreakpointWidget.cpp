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
    setPanel(createPanel(asset::plugin(pluginInstance, "res/modules/Breakpoint.svg")));

    float bottomScrewY = RACK_GRID_HEIGHT - RACK_GRID_WIDTH;
    addChild(createWidget<ScrewBlack>(Vec(RACK_GRID_WIDTH, 0.f)));
    addChild(createWidget<ScrewBlack>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0.f)));
    addChild(createWidget<ScrewBlack>(Vec(RACK_GRID_WIDTH, bottomScrewY)));
    // The Bikeshed wordmark starts just to the right of this screw.
    addChild(createWidget<ScrewBlack>(Vec(box.size.x - 5 * RACK_GRID_WIDTH, bottomScrewY)));

    auto* bufferBars = createWidget<BufferBars>(mm2px(Vec(2.600623f, 67.751106f)));
    bufferBars->box.size = mm2px(Vec(35.437618f, 13.f));
    bufferBars->module = static_cast<Breakpoint*>(module);
    addChild(bufferBars);

    addParam(createParamCentered<BreakpointDelayKnob>(mm2px(Vec(12.82f, 11.449f)), module, Breakpoint::DELAY_PARAM));
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(27.82f, 11.449f)), module, Breakpoint::MIX_PARAM));
    auto* speedKnob = createParamCentered<MediumKnob<false, false>>(mm2px(Vec(12.82f, 32.949f)), module, Breakpoint::SPEED_PARAM);
    speedKnob->addPip(rescale(getDialPositionFromSpeed(-1.f), -1.f, 1.f, 0.f, 1.f));
    speedKnob->addPip(rescale(getDialPositionFromSpeed(1.f), -1.f, 1.f, 0.f, 1.f));
    addParam(speedKnob);
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(27.82f, 32.949f)), module, Breakpoint::FEEDBACK_PARAM));
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(14.82f, 44.449f)), module, Breakpoint::SPEED_CV_PARAM));
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(25.82f, 44.449f)), module, Breakpoint::FEEDBACK_CV_PARAM));
    addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(31.32f, 113.115f)), module, Breakpoint::MASK_PARAM, Breakpoint::MASK_LIGHT));

    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(14.82f, 60.063f)), module, Breakpoint::SPEED_CV_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(25.82f, 60.063f)), module, Breakpoint::FEEDBACK_CV_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(9.32f, 101.114f)), module, Breakpoint::AUDIO_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(20.32f, 101.114f)), module, Breakpoint::CLOCK_INPUT));
    addInput(createInputCentered<DarkPJ301MPort>(mm2px(Vec(31.32f, 101.114f)), module, Breakpoint::SYNC_INPUT));

    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(9.32f, 113.115f)), module, Breakpoint::WET_OUTPUT));
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(20.32f, 113.115f)), module, Breakpoint::MIX_OUTPUT));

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
