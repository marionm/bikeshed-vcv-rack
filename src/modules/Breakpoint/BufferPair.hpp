#pragma once

#include "PlaybackBuffer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace bikeshed {
namespace breakpoint {

template<size_t BufferCapacity>
struct BufferPair {
  PlaybackBuffer<BufferCapacity>& getRenderBuffer() {
    return buffers[renderBufferIndex];
  }

  const PlaybackBuffer<BufferCapacity>& getRenderBuffer() const {
    return buffers[renderBufferIndex];
  }

  void setVarispeed(bool enabled, float requestedSpeed) {
    varispeedEnabled = enabled;
    if (enabled) {
      requestedPlaybackSpeed = requestedSpeed;
    }
  }

  double getPlaybackSamplePosition() const {
    return playbackSamplePosition;
  }

  double getPlaybackReadStep() const {
    return playbackBufferIndex >= 0 ? getReadStep(playbackBufferIndex) : 1.0;
  }

  size_t getAvailablePlaybackSampleCount(size_t activeRenderSampleCount) const {
    return getAvailableSampleCount(playbackBufferIndex, activeRenderSampleCount);
  }

  bool isPlaybackStillRendering() const {
    return playbackBufferIndex == renderBufferIndex;
  }

  size_t getAvailableFadeSampleCount() const {
    return fadeBufferIndex >= 0 ? buffers[fadeBufferIndex].getRenderedSampleCount() : 0;
  }

  size_t getTransitionRemainingSampleCount() const {
    return transitionRemainingSampleCount;
  }

  float getTransitionProgress() const {
    return transitionSampleCount > 1
      ? static_cast<float>(transitionSampleCount - transitionRemainingSampleCount) /
        (transitionSampleCount - 1)
      : 0.f;
  }

  bool isWetActive(size_t activeRenderSampleCount) const {
    return (playbackBufferIndex >= 0 && playbackSamplePosition <
      getAvailableSampleCount(playbackBufferIndex, activeRenderSampleCount)) ||
      transitionRemainingSampleCount > 0;
  }

  bool isOutputSwitchPending() const {
    return pendingRenderBufferIndex >= 0;
  }

  void resetForSampleRateChange() {
    pendingRenderBufferIndex = -1;
    renderBufferIndex = playbackBufferIndex >= 0 ? 1 - playbackBufferIndex : 0;
    renderFollowsPlayback = false;
  }

  bool startPlayback(size_t transitionSampleLimit, size_t inputLatencySampleCount,
    bool playedLastSample) {
    const bool continuesPlayback = renderFollowsPlayback && playedLastSample &&
      playbackSamplePosition == buffers[playbackBufferIndex].getRenderedSampleCount() &&
      buffers[playbackBufferIndex].getRenderedPlaybackSpeed() ==
        getRenderBuffer().getRenderedPlaybackSpeed();
    fadeBufferIndex = playbackBufferIndex;
    fadeSamplePosition = playbackSamplePosition;
    size_t availableFadeSampleCount = getAvailableFadeSampleCount();
    transitionSampleCount = fadeBufferIndex >= 0 &&
      fadeSamplePosition < availableFadeSampleCount
      ? std::min(transitionSampleLimit, static_cast<size_t>(
        std::ceil((availableFadeSampleCount - fadeSamplePosition) / getReadStep(fadeBufferIndex))))
      : 0;
    if (transitionSampleCount == 1) {
      transitionSampleCount = 0;
    }
    playbackBufferIndex = renderBufferIndex;
    playbackSamplePosition = 0;
    lastFadeSample = 0.f;
    transitionRemainingSampleCount = transitionSampleCount;
    pendingRenderBufferIndex = 1 - renderBufferIndex;
    inputSamplesUntilOutputSwitch = inputLatencySampleCount;
    renderFollowsPlayback = false;
    return continuesPlayback;
  }

  bool advanceOutputSwitch() {
    if (!isOutputSwitchPending() || inputSamplesUntilOutputSwitch == 0) {
      return false;
    }
    return --inputSamplesUntilOutputSwitch == 0;
  }

  void completeOutputSwitch() {
    // Signalsmith discards any further output once a buffer reaches capacity.
    renderFollowsPlayback = getRenderBuffer().getRenderedSampleCount() <
      getRenderBuffer().getCapacity();
    renderBufferIndex = pendingRenderBufferIndex;
    pendingRenderBufferIndex = -1;
    getRenderBuffer().clear();
  }

  float readPlaybackSample(size_t activeRenderSampleCount) {
    size_t availableSampleCount = getAvailablePlaybackSampleCount(activeRenderSampleCount);
    if (playbackSamplePosition >= availableSampleCount) {
      return 0.f;
    }
    float sample = buffers[playbackBufferIndex].readSample(playbackSamplePosition, availableSampleCount);
    playbackSamplePosition += getPlaybackReadStep();
    return sample;
  }

  float readFadeSample() {
    size_t availableSampleCount = getAvailableFadeSampleCount();
    // Keep fading the last value if varispeed uses up the tail early.
    if (fadeSamplePosition < availableSampleCount) {
      lastFadeSample = buffers[fadeBufferIndex].readSample(fadeSamplePosition, availableSampleCount);
      fadeSamplePosition += getReadStep(fadeBufferIndex);
    }
    return lastFadeSample;
  }

  void advanceTransition() {
    if (transitionRemainingSampleCount == 0) {
      return;
    }
    if (--transitionRemainingSampleCount == 0) {
      fadeBufferIndex = -1;
      fadeSamplePosition = 0;
      transitionSampleCount = 0;
    }
  }

private:
  double getReadStep(int bufferIndex) const {
    if (!varispeedEnabled) {
      return 1.0;
    }
    // Compensate for the speed that Signalsmith already rendered.
    return static_cast<double>(requestedPlaybackSpeed) /
      buffers[bufferIndex].getRenderedPlaybackSpeed();
  }

  size_t getAvailableSampleCount(int bufferIndex, size_t activeRenderSampleCount) const {
    if (bufferIndex < 0) {
      return 0;
    }
    if (bufferIndex == renderBufferIndex) {
      return activeRenderSampleCount;
    }
    return buffers[bufferIndex].getRenderedSampleCount();
  }

  PlaybackBuffer<BufferCapacity> buffers[2];
  int renderBufferIndex = 0;
  int playbackBufferIndex = -1;
  int fadeBufferIndex = -1;
  int pendingRenderBufferIndex = -1;
  double playbackSamplePosition = 0;
  double fadeSamplePosition = 0;
  float lastFadeSample = 0.f;
  bool varispeedEnabled = false;
  float requestedPlaybackSpeed = 1.f;
  size_t transitionSampleCount = 0;
  size_t transitionRemainingSampleCount = 0;
  size_t inputSamplesUntilOutputSwitch = 0;
  bool renderFollowsPlayback = false;
};

} // namespace breakpoint
} // namespace bikeshed
