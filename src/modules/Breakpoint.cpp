#include "modules/Breakpoint/Breakpoint.hpp"
#include "modules/Breakpoint/ParamQuantities.hpp"

#include <algorithm>
#include <cmath>
#include <math.hpp>

using namespace bikeshed::breakpoint;
using namespace rack;

Breakpoint::Breakpoint() {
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

void Breakpoint::process(const ProcessArgs& args) {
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

  bool clockConnected = getInput(CLOCK_INPUT).isConnected();
  float delay = params[DELAY_PARAM].getValue();
  bool trigger = triggerTiming.process(
    inputs[CLOCK_INPUT].getVoltage(),
    clockConnected,
    inputs[SYNC_INPUT].getVoltage(),
    inputs[RESET_INPUT].getVoltage(),
    delay,
    args.sampleTime
  );
  lights[TRIGGER_DEBUG_LIGHT].setSmoothBrightness(trigger, args.sampleTime);
  if (trigger) {
    if (isRendering && !bufferPair.isOutputSwitchPending()) {
      startPlayback(useVarispeed ? requestedSpeed : getRequestedPlaybackSpeed());
    }
  }

  float wetOut = readWet(args.sampleTime);
  if (trigger || args.frame % 64 == 0) {
    updateBufferProgress(clockConnected, delay, args.sampleTime);
  }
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

void Breakpoint::updateBufferProgress(bool clockConnected, float delay, float sampleTime) {
  float capture = triggerTiming.getCaptureProgress(clockConnected, delay, previousTriggerInterval * sampleTime);
  float playback = bufferPair.getPlaybackRemainingFraction(timestretcher.getRenderedSampleCount());
  int captureIndex = bufferPair.getCaptureBufferIndex();
  bufferProgress[captureIndex].store(capture, std::memory_order_relaxed);
  bufferProgress[1 - captureIndex].store(playback, std::memory_order_relaxed);
}

float Breakpoint::getBufferProgress(int bufferIndex) const {
  return bufferProgress[bufferIndex].load(std::memory_order_relaxed);
}

void Breakpoint::onSampleRateChange(const SampleRateChangeEvent& e) {
  timestretcher.setSampleRate(e.sampleRate);
  // The active playback generation remains valid. Start rendering into a
  // a stretcher configured for the new rate on the next sample.
  isRendering = false;
  bufferPair.resetForSampleRateChange();
  playbackFade.age = 0;
  previousTriggerInterval = 0;
}

float Breakpoint::readAudioInput(float sampleTime) {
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

void Breakpoint::onReset(const ResetEvent& e) {
  Module::onReset(e);
  setVarispeedEnabled(false);
  setPitchCorrectionEnabled(true);
}

bool Breakpoint::getVarispeedEnabled() const {
  return varispeedEnabled.load(std::memory_order_relaxed);
}

void Breakpoint::setVarispeedEnabled(bool enabled) {
  varispeedEnabled.store(enabled, std::memory_order_relaxed);
}

bool Breakpoint::getPitchCorrectionEnabled() const {
  return pitchCorrectionEnabled.load(std::memory_order_relaxed);
}

void Breakpoint::setPitchCorrectionEnabled(bool enabled) {
  pitchCorrectionEnabled.store(enabled, std::memory_order_relaxed);
}

json_t* Breakpoint::dataToJson() {
  json_t* root = json_object();
  json_object_set_new(root, "varispeedEnabled", json_boolean(getVarispeedEnabled()));
  json_object_set_new(root, "pitchCorrectionEnabled", json_boolean(getPitchCorrectionEnabled()));
  return root;
}

void Breakpoint::dataFromJson(json_t* root) {
  setVarispeedEnabled(json_is_true(json_object_get(root, "varispeedEnabled")));
  setPitchCorrectionEnabled(!json_is_false(json_object_get(root, "pitchCorrectionEnabled")));
}

float Breakpoint::getFeedbackGain() {
  float feedbackCv = inputs[FEEDBACK_CV_INPUT].getVoltage() / 10.f;
  return clamp(params[FEEDBACK_PARAM].getValue() + feedbackCv * params[FEEDBACK_CV_PARAM].getValue(),
    0.f, 1.f);
}

float Breakpoint::getRequestedPlaybackSpeed() {
  float dialSpeed = getSpeedFromDial(params[SPEED_PARAM].getValue());
  float speedCv = inputs[SPEED_CV_INPUT].getVoltage() * params[SPEED_CV_PARAM].getValue();
  return std::copysign(clamp(std::abs(dialSpeed) + speedCv, 0.125f, 8.f), dialSpeed);
}

void Breakpoint::startRendering(float playbackSpeed) {
  PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
  renderBuffer.clear();
  renderBuffer.setRenderedPlaybackSpeed(playbackSpeed);
  timestretcher.setPlaybackSpeed(std::abs(playbackSpeed));
  timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
  isRendering = true;
}

void Breakpoint::startPlayback(float nextPlaybackSpeed) {
  timestretcher.flushInput();
  bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
  if (bufferPair.getRenderBuffer().getRenderedSampleCount() == 0) {
    return;
  }

  outgoingFade = playbackFade;
  // Reverse needs the newest sample first. End its capture at the trigger
  // so the full buffer is available at the next trigger.
  size_t outputSwitchDelay = nextPlaybackSpeed < 0.f
    ? 0
    : timestretcher.getInputLatencySampleCount();
  bool continuesPlayback = bufferPair.startPlayback(transitionSamples,
    outputSwitchDelay, playedLastSample, playbackFade.age);
  playbackFade.fadeIn = !continuesPlayback && bufferPair.getTransitionRemainingSampleCount() == 0;
  previousTriggerInterval = playbackFade.age;
  playbackFade.age = 0;
  playbackFade.endGain = 1.f;
  if (playbackFade.fadeIn && playedLastSample &&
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

void Breakpoint::advanceOutputSwitch() {
  if (bufferPair.advanceOutputSwitch()) {
    completeOutputSwitch();
  }
}

void Breakpoint::completeOutputSwitch() {
  // Keep a render block wholly within one logical capture generation.
  timestretcher.flushInput();
  bufferPair.getRenderBuffer().setRenderedSampleCount(timestretcher.getRenderedSampleCount());
  bufferPair.completeOutputSwitch();
  PlaybackBuffer<bufferSize>& renderBuffer = bufferPair.getRenderBuffer();
  renderBuffer.setRenderedPlaybackSpeed(pendingRenderPlaybackSpeed);
  timestretcher.setOutputBuffer(renderBuffer.getSamples(), renderBuffer.getCapacity());
}

float Breakpoint::getEdgeGain(double sampleCount, float fadeSampleCount) const {
  float t = std::min(1.f, static_cast<float>(sampleCount) / fadeSampleCount);
  return t * t * (3.f - 2.f * t);
}

bool Breakpoint::isWetActive() const {
  return releaseRemainingSampleCount > 0 || hadWetAudio;
}

void Breakpoint::startWetRelease() {
  releaseVoltage = lastWetVoltage;
  releaseRemainingSampleCount = wetReleaseSampleCount;
}

float Breakpoint::readWet(float sampleTime) {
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
  if (playbackFade.fadeIn) {
    playback *= getEdgeGain(playbackFade.age, edgeFadeSamples);
  }

  // An external clock can vary. Leave the tail at full gain when it is
  // expected to reach the next trigger so a contiguous join stays seamless.
  float targetEndGain = 1.f;
  if (hasPlaybackSample && !bufferPair.isPlaybackStillRendering()) {
    double remainingSamples = bufferPair.getRemainingPlaybackSampleCount(renderedSampleCount);
    if (playbackFade.age + remainingSamples + edgeFadeSamples < previousTriggerInterval) {
      targetEndGain = getEdgeGain(std::max(0.0, remainingSamples - 1.0), edgeFadeSamples);
    }
  }
  float endGainStep = 2.f / edgeFadeSamples;
  playbackFade.endGain += clamp(targetEndGain - playbackFade.endGain, -endGainStep, endGainStep);
  playback *= playbackFade.endGain;

  if (bufferPair.getTransitionRemainingSampleCount() > 0) {
    float previousGain = outgoingFade.fadeIn
      ? getEdgeGain(outgoingFade.age++, edgeFadeSamples)
      : 1.f;
    float previous = bufferPair.readFadeSample() * previousGain * outgoingFade.endGain;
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
  ++playbackFade.age;
  return playback;
}
