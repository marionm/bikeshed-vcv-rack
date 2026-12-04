#include "Bikeshed.hpp"
#include "components/Knob.hpp"
#include "dsp/Timestretcher.hpp"
#include "modules/Breakpoint/BufferPair.hpp"
#include "modules/Breakpoint/TriggerTiming.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <math.hpp>

using namespace bikeshed;
using namespace rack;

namespace {

float getSpeedFromDial(float position) {
  float magnitude = std::exp2(6.f * std::abs(position) - 3.f);
  return position < 0.f ? -magnitude : magnitude;
}

float getDialPositionFromSpeed(float speed) {
  float magnitude = clamp(std::abs(speed), 0.125f, 8.f);
  float position = (std::log2(magnitude) + 3.f) / 6.f;
  // Keep -1/8x on the reverse side of noon.
  return speed < 0.f ? -std::max(position, 1e-7f) : position;
}

struct PlaybackSpeedQuantity : ParamQuantity {
  float getDisplayValue() override {
    return getSpeedFromDial(getValue());
  }

  void setDisplayValue(float speed) override {
    setImmediateValue(getDialPositionFromSpeed(speed));
  }
};

} // namespace

struct Breakpoint : Module {
  enum ParamId {
    DELAY_PARAM,
    MASK_PARAM,
    MIX_PARAM,
    SPEED_PARAM,
    SPEED_CV_PARAM,
    FEEDBACK_PARAM = 6, // Slot 5 held the former Pitch Correction knob.
    FEEDBACK_CV_PARAM,
    NUM_PARAMS
  };

  enum InputId {
    AUDIO_INPUT,
    CLOCK_INPUT,
    SYNC_INPUT,
    RESET_INPUT,
    SPEED_CV_INPUT,
    FEEDBACK_CV_INPUT,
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

  struct DelayQuantity : ParamQuantity {
    bool isClockConnected() const {
      return module && module->inputs[CLOCK_INPUT].isConnected();
    }

    float getMinValue() override {
      return isClockConnected() ? 1.f : ParamQuantity::getMinValue();
    }

    float getDisplayValue() override {
      float delay = getValue();
      return isClockConnected() ? breakpoint::TriggerTiming::getClockDelayPulseCount(delay) : delay;
    }

    void setDisplayValue(float delay) override {
      setImmediateValue(isClockConnected() ? std::round(delay) : delay);
    }

    std::string getUnit() override {
      if (!isClockConnected()) {
        return ParamQuantity::getUnit();
      }
      return getDisplayValue() == 1.f ? " pulse" : " pulses";
    }
  };

  Breakpoint() {
    config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);

    configInput(AUDIO_INPUT, "Audio");
    configInput(CLOCK_INPUT, "Clock");
    configInput(SYNC_INPUT, "Sync");
    configInput(RESET_INPUT, "Reset");

    configOutput(MIX_OUTPUT, "Mix");
    configOutput(WET_OUTPUT, "Wet");
    configBypass(AUDIO_INPUT, MIX_OUTPUT);

    configParam<DelayQuantity>(DELAY_PARAM, 0.f, 8.f, 1.f, "Delay", " s");
    configParam(MIX_PARAM, 0.f, 1.f, .5f, "Mix", "%", 0.f, 100.f);
    configParam<PlaybackSpeedQuantity>(SPEED_PARAM, -1.f, 1.f, 2.f / 3.f, "Playback speed", "x");

    configInput(SPEED_CV_INPUT, "Playback speed CV");
    configParam(SPEED_CV_PARAM, -1.f, 1.f, 0.f, "Playback speed CV", "%", 0.f, 100.f);
    configParam(FEEDBACK_PARAM, 0.f, 1.f, 0.f, "Feedback", "%", 0.f, 100.f);
    configInput(FEEDBACK_CV_INPUT, "Feedback CV");
    configParam(FEEDBACK_CV_PARAM, -1.f, 1.f, 0.f, "Feedback CV", "%", 0.f, 100.f);

    configButton(MASK_PARAM, "Mask dry output");
  }

  void process(const ProcessArgs& args) override {
    bool masked = params[MASK_PARAM].getValue() >= .5f;
    lights[MASK_LIGHT].setBrightness(masked ? 1.f : 0.f);

    float audioIn = readAudioInput(args.sampleTime);
    bool useVarispeed = getVarispeedEnabled();
    float requestedSpeed = useVarispeed ? getRequestedPlaybackSpeed() : 1.f;
    bufferPair.setVarispeed(useVarispeed, requestedSpeed);
    if (!isRendering) {
      startRendering(useVarispeed ? requestedSpeed : getRequestedPlaybackSpeed());
    }
    if (isRendering) {
      timestretcher.setPitchCorrectionEnabled(getPitchCorrectionEnabled());
      float feedback = getFeedbackGain() *
        clamp(lastWetVoltage, -feedbackVoltageLimit, feedbackVoltageLimit);
      timestretcher.pushInput(audioIn + feedback);
      // The fade can own the next render buffer for at most one input block.
      if (!bufferPair.isRenderBufferFading()) {
        timestretcher.render();
      }
      advanceOutputSwitch();
    }

    bool trigger = triggerTiming.process(
      inputs[CLOCK_INPUT].getVoltage(),
      getInput(CLOCK_INPUT).isConnected(),
      inputs[SYNC_INPUT].getVoltage(),
      inputs[RESET_INPUT].getVoltage(),
      params[DELAY_PARAM].getValue(),
      args.sampleTime
    );
    lights[TRIGGER_DEBUG_LIGHT].setSmoothBrightness(trigger, args.sampleTime);
    if (trigger) {
      if (isRendering && !bufferPair.isOutputSwitchPending()) {
        startPlayback(useVarispeed ? requestedSpeed : getRequestedPlaybackSpeed());
      }
    }

    float wetOut = readWet(args.sampleTime);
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
    samplesSincePlaybackStart = 0;
    previousTriggerInterval = 0;
  }

  float readAudioInput(float sampleTime) {
    bool connected = inputs[AUDIO_INPUT].isConnected();
    float voltage = connected ? inputs[AUDIO_INPUT].getVoltage() : 0.f;
    if (connected != audioInputConnected) {
      audioInputConnected = connected;
      inputFadeStart = lastInputVoltage;
      inputFadeProgress = 0.f;
    }

    // Apply cable fades before capture so the voltage step cannot be replayed.
    if (inputFadeProgress < 1.f) {
      float t = inputFadeProgress;
      voltage = crossfade(inputFadeStart, voltage, t * t * (3.f - 2.f * t));
      inputFadeProgress = std::min(1.f, t + sampleTime / inputFadeTime);
    }
    lastInputVoltage = voltage;
    return voltage;
  }

  void onReset(const ResetEvent& e) override {
    Module::onReset(e);
    setVarispeedEnabled(false);
    setPitchCorrectionEnabled(true);
  }

  bool getVarispeedEnabled() const {
    return varispeedEnabled.load(std::memory_order_relaxed);
  }

  void setVarispeedEnabled(bool enabled) {
    varispeedEnabled.store(enabled, std::memory_order_relaxed);
  }

  bool getPitchCorrectionEnabled() const {
    return pitchCorrectionEnabled.load(std::memory_order_relaxed);
  }

  void setPitchCorrectionEnabled(bool enabled) {
    pitchCorrectionEnabled.store(enabled, std::memory_order_relaxed);
  }

  json_t* dataToJson() override {
    json_t* root = json_object();
    json_object_set_new(root, "varispeedEnabled", json_boolean(getVarispeedEnabled()));
    json_object_set_new(root, "pitchCorrectionEnabled", json_boolean(getPitchCorrectionEnabled()));
    return root;
  }

  void dataFromJson(json_t* root) override {
    setVarispeedEnabled(json_is_true(json_object_get(root, "varispeedEnabled")));
    setPitchCorrectionEnabled(!json_is_false(json_object_get(root, "pitchCorrectionEnabled")));
  }

  float getFeedbackGain() {
    float feedbackCv = inputs[FEEDBACK_CV_INPUT].getVoltage() / 10.f;
    return clamp(params[FEEDBACK_PARAM].getValue() + feedbackCv * params[FEEDBACK_CV_PARAM].getValue(),
      0.f, 1.f);
  }

  float getRequestedPlaybackSpeed() {
    float dialSpeed = getSpeedFromDial(params[SPEED_PARAM].getValue());
    float speedCv = inputs[SPEED_CV_INPUT].getVoltage() * params[SPEED_CV_PARAM].getValue();
    return std::copysign(clamp(std::abs(dialSpeed) + speedCv, 0.125f, 8.f), dialSpeed);
  }

  void startRendering(float playbackSpeed) {
    breakpoint::PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
    renderBuffer.clear();
    renderBuffer.setRenderedPlaybackSpeed(playbackSpeed);
    timestretcher.setPlaybackSpeed(std::abs(playbackSpeed));
    timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
    isRendering = true;
  }

  void startPlayback(float nextPlaybackSpeed) {
    timestretcher.flushInput();
    bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
    if (bufferPair.getRenderBuffer().getRenderedSampleCount() == 0) {
      return;
    }

    fadeInOutgoing = fadeInPlayback;
    outgoingFadeAge = samplesSincePlaybackStart;
    outgoingEndGain = playbackEndGain;
    // Reverse needs the newest sample first. End its capture at the trigger
    // so the full buffer is available at the next trigger.
    size_t outputSwitchDelay = nextPlaybackSpeed < 0.f
      ? 0
      : timestretcher.getInputLatencySampleCount();
    bool continuesPlayback = bufferPair.startPlayback(transitionSamples,
      outputSwitchDelay, playedLastSample, samplesSincePlaybackStart);
    fadeInPlayback = !continuesPlayback && bufferPair.getTransitionRemainingSampleCount() == 0;
    previousTriggerInterval = samplesSincePlaybackStart;
    samplesSincePlaybackStart = 0;
    playbackEndGain = 1.f;
    if (fadeInPlayback && playedLastSample &&
        bufferPair.getTransitionRemainingSampleCount() == 0) {
      startWetRelease();
    }
    // The newly latched rate applies to the stream immediately. During the
    // pending window its output extends the old playback buffer; after the
    // switch it fills the new logical capture buffer.
    pendingRenderPlaybackSpeed = nextPlaybackSpeed;
    timestretcher.setPlaybackSpeed(std::abs(nextPlaybackSpeed));
    if (outputSwitchDelay == 0) {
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
    timestretcher.flushInput();
    bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
    bufferPair.completeOutputSwitch();
    breakpoint::PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
    renderBuffer.setRenderedPlaybackSpeed(pendingRenderPlaybackSpeed);
    timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
  }

  float getEdgeGain(double sampleCount, float fadeSampleCount) const {
    float t = std::min(1.f, static_cast<float>(sampleCount) / fadeSampleCount);
    return t * t * (3.f - 2.f * t);
  }

  bool isWetActive() const {
    return releaseRemainingSampleCount > 0 || hadWetAudio;
  }

  void startWetRelease() {
    releaseVoltage = lastWetVoltage;
    releaseRemainingSampleCount = wetReleaseSampleCount;
  }

  float readWet(float sampleTime) {
    double playbackSamplePosition = bufferPair.getPlaybackSamplePosition();
    size_t renderedSampleCount = timestretcher.getRenderedSampleCount();
    size_t availablePlaybackSampleCount = bufferPair.getAvailablePlaybackSampleCount(
      renderedSampleCount);
    bool hasPlaybackSample = playbackSamplePosition >= 0.0 &&
      playbackSamplePosition < availablePlaybackSampleCount;
    bool hasWetAudio = bufferPair.isWetActive(renderedSampleCount);
    if (!hasWetAudio && hadWetAudio) {
      startWetRelease();
    }

    float edgeFadeSamples = edgeFadeTime / sampleTime;
    float playback = bufferPair.readPlaybackSample(renderedSampleCount);
    if (fadeInPlayback) {
      playback *= getEdgeGain(samplesSincePlaybackStart, edgeFadeSamples);
    }

    // An external clock can vary. Leave the tail at full gain when it is
    // expected to reach the next trigger so a contiguous join stays seamless.
    float targetEndGain = 1.f;
    if (hasPlaybackSample && !bufferPair.isPlaybackStillRendering()) {
      double remainingSamples = bufferPair.getRemainingPlaybackSampleCount(renderedSampleCount);
      if (samplesSincePlaybackStart + remainingSamples + edgeFadeSamples < previousTriggerInterval) {
        targetEndGain = getEdgeGain(std::max(0.0, remainingSamples - 1.0), edgeFadeSamples);
      }
    }
    float endGainStep = 2.f / edgeFadeSamples;
    playbackEndGain += clamp(targetEndGain - playbackEndGain, -endGainStep, endGainStep);
    playback *= playbackEndGain;

    if (bufferPair.getTransitionRemainingSampleCount() > 0) {
      float previousGain = fadeInOutgoing
        ? getEdgeGain(outgoingFadeAge++, edgeFadeSamples)
        : 1.f;
      float previous = bufferPair.readFadeSample() * previousGain * outgoingEndGain;
      float t = bufferPair.getTransitionProgress();
      t = t * t * (3.f - 2.f * t);
      playback = std::cos(0.5f * M_PI * t) * previous + std::sin(0.5f * M_PI * t) * playback;
      bufferPair.advanceTransition();
    }

    // Release from the last audible value when there is no tail to fade.
    if (releaseRemainingSampleCount > 0) {
      playback += releaseVoltage *
        (static_cast<float>(releaseRemainingSampleCount) / wetReleaseSampleCount);
      --releaseRemainingSampleCount;
    }
    playedLastSample = hasPlaybackSample;
    hadWetAudio = hasWetAudio;
    lastWetVoltage = playback;
    ++samplesSincePlaybackStart;
    return playback;
  }

  // Supports just under 11 seconds at 192 kHz. Two fixed output generations
  // reserve 16 MiB; the outgoing playback tail is faded inline while its slot
  // is reused from the beginning for the next capture.
  static constexpr int bufferSize = 1 << 21;
  static constexpr int transitionSamples = Timestretcher::maxInputSamplesPerRender;
  static constexpr float feedbackVoltageLimit = 10.f;
  static constexpr int wetReleaseSampleCount = 256;
  static constexpr float edgeFadeTime = 0.010f;
  static constexpr float inputFadeTime = 0.005f;
  static constexpr float dryFadeTime = 0.005f;
  breakpoint::BufferPair<bufferSize> bufferPair;
  std::atomic<bool> varispeedEnabled{false};
  std::atomic<bool> pitchCorrectionEnabled{true};
  bool isRendering = false;
  bool fadeInPlayback = true;
  bool fadeInOutgoing = true;
  size_t samplesSincePlaybackStart = 0;
  size_t previousTriggerInterval = 0;
  size_t outgoingFadeAge = 0;
  float playbackEndGain = 1.f;
  float outgoingEndGain = 1.f;
  bool playedLastSample = false;
  bool hadWetAudio = false;
  int releaseRemainingSampleCount = 0;
  float releaseVoltage = 0.f;
  float lastWetVoltage = 0.f;
  bool audioInputConnected = false;
  float inputFadeStart = 0.f;
  float inputFadeProgress = 1.f;
  float lastInputVoltage = 0.f;
  float dryGain = 1.f;
  float pendingRenderPlaybackSpeed = 1.f;
  Timestretcher timestretcher;
  breakpoint::TriggerTiming triggerTiming;
};

struct BreakpointDelayKnob : MediumKnob<false, true> {
  void step() override {
    auto* quantity = static_cast<Breakpoint::DelayQuantity*>(getParamQuantity());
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

    x = 67.74;
    y = 94.5;
    d = 11;
    addParam(createParamCentered<SmallKnob<>>(mm2px(Vec(x + d * 0, y)), module, Breakpoint::SPEED_CV_PARAM));
    addParam(createParamCentered<SmallKnob<false, true>>(mm2px(Vec(x + d * 2, y)), module, Breakpoint::FEEDBACK_PARAM));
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

Model* breakpointModel = createModel<Breakpoint, BreakpointWidget>("Breakpoint");
