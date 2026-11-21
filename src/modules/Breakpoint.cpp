#include "Bikeshed.hpp"
#include "components/Knob.hpp"
#include "dsp/Timestretcher.hpp"
#include "modules/Breakpoint/BufferPair.hpp"

#include <algorithm>
#include <cmath>
#include <math.hpp>

using namespace bikeshed;
using namespace rack;

struct Breakpoint : Module {
  enum ParamId {
    DELAY_PARAM,
    MASK_PARAM,
    MIX_PARAM,
    SPEED_PARAM,
    SPEED_CV_PARAM,
    NUM_PARAMS
  };

  enum InputId {
    AUDIO_INPUT,
    CLOCK_INPUT,
    SYNC_INPUT,
    RESET_INPUT,
    SPEED_CV_INPUT,
    NUM_INPUTS
  };

  enum OutputId {
    MIX_OUTPUT,
    WET_OUTPUT,
    NUM_OUTPUTS
  };

  enum LightId {
    MASK_LIGHT,

    TRIGGER_DEBUG_LIGHT,
    STOPPED_DEBUG_LIGHT,
    PLAYING_DEBUG_LIGHT,
    NUM_LIGHTS
  };

  Breakpoint() {
    config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);

    configInput(AUDIO_INPUT, "Audio");
    configInput(CLOCK_INPUT, "Clock");
    configInput(SYNC_INPUT, "Sync");
    configInput(RESET_INPUT, "Reset");

    configOutput(MIX_OUTPUT, "Mix");
    configOutput(WET_OUTPUT, "Wet");

    // TODO: Snapping, tooltip units, depending on clock input connectedness
    configParam(DELAY_PARAM, 0.f, 8.f, 1.f, "Delay");
    configParam(MIX_PARAM, 0.f, 1.f, .5f, "Mix");
    // TODO: Snap to ints, and fractions? But still allow smooth? Possible?
    configParam(SPEED_PARAM, 0.125f, 16.f, 2.f, "Playback speed");

    // TODO: More CV inputs - delay
    std::string speedCvLabel = "Playback speed CV";
    configInput(SPEED_CV_INPUT, speedCvLabel);
    configParam(SPEED_CV_PARAM, -1.f, 1.f, 0.f, speedCvLabel);

    configButton(MASK_PARAM, "Mask dry output");
  }

  void process(const ProcessArgs& args) override {
    bool masked = params[MASK_PARAM].getValue() >= .5f;
    lights[MASK_LIGHT].setBrightness(masked ? 1.f : 0.f);

    float audioIn = inputs[AUDIO_INPUT].getVoltage();
    if (!isRendering) {
      startRendering();
    }
    if (isRendering) {
      timestretcher.pushInput(audioIn);
      timestretcher.render();
      advanceOutputSwitch();
    }

    bool sync = syncTrigger.process(inputs[SYNC_INPUT].getVoltage());
    bool reset = resetTrigger.process(inputs[RESET_INPUT].getVoltage());
    if (sync || reset) {
      clockDivider.reset();
      timer.reset();
    }

    clockDivider.setDivision(params[DELAY_PARAM].getValue());
    bool clockElapsed = clockTrigger.process(inputs[CLOCK_INPUT].getVoltage()) && clockDivider.process();
    bool timeElapsed = timer.process(args.sampleTime) >= params[DELAY_PARAM].getValue();
    bool trigger = reset || (getInput(CLOCK_INPUT).isConnected() ? clockElapsed : timeElapsed);
    lights[TRIGGER_DEBUG_LIGHT].setSmoothBrightness(trigger, args.sampleTime);
    if (trigger) {
      clockDivider.reset();
      timer.reset();
      if (isRendering && !bufferPair.isOutputSwitchPending()) {
        startPlayback();
      }
    }

    float wetOut = readWet();
    bool wetActive = isWetActive();
    float dryTarget = (wetActive && masked) ? 0.f : 1.f;
    float dryStep = args.sampleTime / dryFadeTime;
    dryGain += std::max(-dryStep, std::min(dryStep, dryTarget - dryGain));

    lights[PLAYING_DEBUG_LIGHT].setSmoothBrightness(wetActive, args.sampleTime);
    lights[STOPPED_DEBUG_LIGHT].setSmoothBrightness(!wetActive, args.sampleTime);

    float dryOut = audioIn * dryGain;

    outputs[MIX_OUTPUT].setVoltage(crossfade(dryOut, wetOut, params[MIX_PARAM].getValue()));
    outputs[WET_OUTPUT].setVoltage(wetOut);
  }

  void onSampleRateChange(const SampleRateChangeEvent& e) override {
    timestretcher.setSampleRate(e.sampleRate);
    // The active playback generation remains valid. Start rendering into a
    // a stretcher configured for the new rate on the next sample.
    isRendering = false;
    bufferPair.resetForSampleRateChange();
  }

  float getLatchedPlaybackSpeed() {
    float speedCv = inputs[SPEED_CV_INPUT].getVoltage() * params[SPEED_CV_PARAM].getValue();
    return clamp(params[SPEED_PARAM].getValue() + speedCv, 0.125f, 16.f);
  }

  void startRendering() {
    breakpoint::PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
    renderBuffer.clear();
    timestretcher.setPlaybackSpeed(getLatchedPlaybackSpeed());
    timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
    isRendering = true;
  }

  void startPlayback() {
    timestretcher.finish();
    bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
    if (bufferPair.getRenderBuffer().getRenderedSampleCount() == 0) {
      return;
    }

    bufferPair.startPlayback(transitionSamples, timestretcher.getInputLatencySampleCount());
    // The newly latched rate applies to the stream immediately. During the
    // pending window its output extends the old playback buffer; after the
    // switch it fills the new logical capture buffer.
    timestretcher.setPlaybackSpeed(getLatchedPlaybackSpeed());
    if (timestretcher.getInputLatencySampleCount() == 0) {
      completeOutputSwitch();
    }
  }

  void advanceOutputSwitch() {
    if (bufferPair.advanceOutputSwitch()) {
      completeOutputSwitch();
    }
  }

  void completeOutputSwitch() {
    // Keep a render block wholly within one logical capture generation.
    timestretcher.finish();
    bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
    bufferPair.completeOutputSwitch();
    breakpoint::PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
    timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
  }

  float getPlaybackGain(size_t sampleIndex, size_t availableSampleCount) const {
    if (sampleIndex >= availableSampleCount) {
      return 0.f;
    }

    float fadeIn = std::min(1.f, static_cast<float>(sampleIndex) / wetFadeSampleCount);
    float fadeOut = std::min(1.f, static_cast<float>(availableSampleCount - sampleIndex) / wetFadeSampleCount);
    return std::sin(0.5f * M_PI * std::min(fadeIn, fadeOut));
  }

  bool isWetActive() const {
    return bufferPair.isWetActive(timestretcher.getRenderedSampleCount());
  }

  float readWet() {
    size_t playbackSampleIndex = bufferPair.getPlaybackSampleIndex();
    size_t availablePlaybackSampleCount = bufferPair.getAvailablePlaybackSampleCount(
      timestretcher.getRenderedSampleCount());
    float playback = bufferPair.readPlaybackSample(timestretcher.getRenderedSampleCount()) *
      getPlaybackGain(playbackSampleIndex, availablePlaybackSampleCount);
    if (bufferPair.getTransitionRemainingSampleCount() > 0) {
      float previous = bufferPair.readFadeSample();
      float t = bufferPair.getTransitionProgress();
      float result = std::cos(0.5f * M_PI * t) * previous + std::sin(0.5f * M_PI * t) * playback;
      bufferPair.advanceTransition();
      return result;
    }
    return playback;
  }

  // Supports just under 11 seconds at 192 kHz. Two fixed output generations
  // reserve 16 MiB; the outgoing playback tail is faded inline while its slot
  // is reused from the beginning for the next capture.
  static constexpr int bufferSize = 1 << 21;
  static constexpr int transitionSamples = 256;
  static constexpr int wetFadeSampleCount = 256;
  static constexpr float dryFadeTime = 0.005f;
  breakpoint::BufferPair<bufferSize> bufferPair;
  bool isRendering = false;
  float dryGain = 1.f;
  Timestretcher timestretcher;

  dsp::SchmittTrigger clockTrigger;
  dsp::SchmittTrigger syncTrigger;
  dsp::SchmittTrigger resetTrigger;
  dsp::ClockDivider clockDivider;
  dsp::Timer timer;
};

struct BreakpointWidget : app::ModuleWidget {
  BreakpointWidget(Module* module) {
    setModule(module);
    setPanel(createPanel(asset::plugin(pluginInstance, "res/modules/EntropyPool.svg")));

    float x = 62.74;
    float y = 82;
    float d = 16;
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::DELAY_PARAM));
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::MIX_PARAM));
    addParam(createParamCentered<MediumKnob<false, true>>(mm2px(Vec(x + d * 2, y)), module, Breakpoint::SPEED_PARAM));
    addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(x + d * 3, y)), module, Breakpoint::MASK_PARAM, Breakpoint::MASK_LIGHT));

    x = 67.74;
    y = 94.5;
    d = 11;
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::SPEED_CV_PARAM));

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

    x = 111.74;
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::MIX_OUTPUT));
    addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(x + d * 1, y)), module, Breakpoint::WET_OUTPUT));

  }
};

Model* breakpointModel = createModel<Breakpoint, BreakpointWidget>("Breakpoint");
