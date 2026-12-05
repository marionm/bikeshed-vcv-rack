#pragma once

#include "BufferPair.hpp"
#include "TriggerTiming.hpp"
#include "dsp/Timestretcher.hpp"

#include <atomic>
#include <rack.hpp>

struct Breakpoint : rack::Module {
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

  Breakpoint();
  void process(const ProcessArgs& args) override;
  void onSampleRateChange(const SampleRateChangeEvent& e) override;
  void onReset(const ResetEvent& e) override;
  json_t* dataToJson() override;
  void dataFromJson(json_t* root) override;

  bool getVarispeedEnabled() const;
  void setVarispeedEnabled(bool enabled);
  bool getPitchCorrectionEnabled() const;
  void setPitchCorrectionEnabled(bool enabled);
  float getBufferProgress(int bufferIndex) const;

private:
  float readAudioInput(float sampleTime);
  float getFeedbackGain();
  float getRequestedPlaybackSpeed();
  void startRendering(float playbackSpeed);
  void startPlayback(float nextPlaybackSpeed);
  void advanceOutputSwitch();
  void completeOutputSwitch();
  float getEdgeGain(double sampleCount, float fadeSampleCount) const;
  bool isWetActive() const;
  void startWetRelease();
  float readWet(float sampleTime);
  void updateBufferProgress(bool clockConnected, float delay, float sampleTime);

  // Supports just under 11 seconds at 192 kHz. Two fixed output generations
  // reserve 16 MiB; the outgoing playback tail is faded inline while its slot
  // is reused from the beginning for the next capture.
  static constexpr int bufferSize = 1 << 21;
  static constexpr int transitionSamples = bikeshed::Timestretcher::maxInputSamplesPerRender;
  static constexpr float feedbackVoltageLimit = 10.f;
  static constexpr int wetReleaseSampleCount = 256;
  static constexpr float edgeFadeTime = 0.010f;
  static constexpr float inputFadeTime = 0.005f;
  static constexpr float dryFadeTime = 0.005f;

  bikeshed::breakpoint::BufferPair<bufferSize> bufferPair;
  bikeshed::breakpoint::TriggerTiming triggerTiming;
  bikeshed::Timestretcher timestretcher;
  bool isRendering = false;
  float pendingRenderPlaybackSpeed = 1.f;
  std::atomic<bool> varispeedEnabled{false};
  std::atomic<bool> pitchCorrectionEnabled{true};
  std::atomic<float> bufferProgress[2]{{0.f}, {0.f}};

  struct PlaybackFade {
    bool fadeIn = true;
    size_t age = 0;
    float endGain = 1.f;
  };

  PlaybackFade playbackFade;
  PlaybackFade outgoingFade;
  size_t previousTriggerInterval = 0;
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
};
