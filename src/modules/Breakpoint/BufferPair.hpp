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

  int getCaptureBufferIndex() const {
    return isOutputSwitchPending() ? pendingRenderBufferIndex : renderBufferIndex;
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

  double getRemainingPlaybackSampleCount(size_t activeRenderSampleCount) const {
    return getRemainingOutputSampleCount(playbackSamplePosition,
      getAvailablePlaybackSampleCount(activeRenderSampleCount), getPlaybackReadStep());
  }

  float getPlaybackRemainingFraction(size_t activeRenderSampleCount) const {
    size_t sampleCount = getAvailablePlaybackSampleCount(activeRenderSampleCount);
    if (!hasSampleAtPosition(playbackSamplePosition, sampleCount)) {
      return 0.f;
    }
    if (getPlaybackReadStep() < 0.0) {
      double extent = playbackStartPosition > 0.0 ? playbackStartPosition + 1.0 : sampleCount;
      return std::min(1.0, (playbackSamplePosition + 1.0) / extent);
    }
    return 1.0 - playbackSamplePosition / sampleCount;
  }

  bool isPlaybackStillRendering() const {
    return playbackBufferIndex == renderBufferIndex;
  }

  size_t getAvailableFadeSampleCount() const {
    return fadeSampleCount;
  }

  bool isRenderBufferFading() const {
    return transitionRemainingSampleCount > 0 && renderBufferIndex == fadeBufferIndex;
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
    return hasSampleAtPosition(playbackSamplePosition,
      getAvailablePlaybackSampleCount(activeRenderSampleCount)) ||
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
    bool playedLastSample, size_t previousCycleSampleCount) {
    const bool continuesPlayback = renderFollowsPlayback && playedLastSample &&
      getReadStep(renderBufferIndex) > 0.0 &&
      playbackSamplePosition == buffers[playbackBufferIndex].getRenderedSampleCount() &&
      buffers[playbackBufferIndex].getRenderedPlaybackSpeed() ==
        getRenderBuffer().getRenderedPlaybackSpeed();
    fadeBufferIndex = playbackBufferIndex;
    fadeSamplePosition = playbackSamplePosition;
    fadeSampleCount = fadeBufferIndex >= 0 ? buffers[fadeBufferIndex].getRenderedSampleCount() : 0;
    size_t availableFadeSampleCount = getAvailableFadeSampleCount();
    transitionSampleCount = 0;
    fadeGuard.sampleCount = 0;
    if (fadeBufferIndex >= 0 && availableFadeSampleCount > 0) {
      double fadeReadStep = getReadStep(fadeBufferIndex);
      if (playedLastSample && fadeReadStep < 0.0) {
        fadeGuard = buffers[fadeBufferIndex].getReverseGuard();
      }
      if (fadeSamplePosition >= -static_cast<double>(fadeGuard.sampleCount) &&
          fadeSamplePosition < availableFadeSampleCount) {
        double remainingSamples = fadeReadStep < 0.0
          ? 1.0 + std::floor((fadeGuard.sampleCount + fadeSamplePosition) / -fadeReadStep)
          : getRemainingOutputSampleCount(fadeSamplePosition, availableFadeSampleCount, fadeReadStep);
        transitionSampleCount = std::min(transitionSampleLimit,
          static_cast<size_t>(std::ceil(remainingSamples)));
      }
    }
    if (transitionSampleCount == 1) {
      transitionSampleCount = 0;
    }
    playbackBufferIndex = renderBufferIndex;
    playbackSamplePosition = 0;
    double readStep = getPlaybackReadStep();
    if (readStep < 0.0) {
      size_t renderedSampleCount = getRenderBuffer().getRenderedSampleCount();
      if (renderedSampleCount > 0) {
        playbackSamplePosition = renderedSampleCount - 1;
        // At slow speeds, reverse the oldest portion that fits in a cycle.
        if (previousCycleSampleCount > 0) {
          playbackSamplePosition = std::min(playbackSamplePosition,
            (previousCycleSampleCount - 1) * -readStep);
        }
      }
    }
    playbackStartPosition = playbackSamplePosition;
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
    const auto& previous = getRenderBuffer();
    renderFollowsPlayback = previous.getRenderedSampleCount() < previous.getCapacity();
    renderBufferIndex = pendingRenderBufferIndex;
    pendingRenderBufferIndex = -1;
    getRenderBuffer().clear();
    if (renderFollowsPlayback) {
      getRenderBuffer().copyReverseGuardFrom(previous);
    }
  }

  float readPlaybackSample(size_t activeRenderSampleCount) {
    size_t availableSampleCount = getAvailablePlaybackSampleCount(activeRenderSampleCount);
    if (!hasSampleAtPosition(playbackSamplePosition, availableSampleCount)) {
      return 0.f;
    }
    float sample = buffers[playbackBufferIndex].readSample(playbackSamplePosition, availableSampleCount);
    playbackSamplePosition += getPlaybackReadStep();
    return sample;
  }

  float readFadeSample() {
    size_t availableSampleCount = getAvailableFadeSampleCount();
    if (fadeSamplePosition < 0.0 && fadeSamplePosition >= -static_cast<double>(fadeGuard.sampleCount)) {
      lastFadeSample = fadeGuard.readSample(fadeSamplePosition, buffers[fadeBufferIndex].getSamples()[0]);
      fadeSamplePosition += getReadStep(fadeBufferIndex);
      return lastFadeSample;
    }
    // Keep fading the last value if varispeed uses up the tail early.
    if (hasSampleAtPosition(fadeSamplePosition, availableSampleCount)) {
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
      fadeSampleCount = 0;
      fadeGuard.sampleCount = 0;
      transitionSampleCount = 0;
    }
  }

private:
  bool hasSampleAtPosition(double position, size_t sampleCount) const {
    return position >= 0.0 && position < sampleCount;
  }

  double getRemainingOutputSampleCount(double position, size_t sampleCount, double readStep) const {
    if (readStep < 0.0) {
      return 1.0 + std::floor(position / -readStep);
    }
    return (sampleCount - position) / readStep;
  }

  double getReadStep(int bufferIndex) const {
    float renderedSpeed = buffers[bufferIndex].getRenderedPlaybackSpeed();
    if (!varispeedEnabled) {
      return renderedSpeed < 0.f ? -1.0 : 1.0;
    }
    // Compensate for the speed that Signalsmith already rendered.
    return static_cast<double>(requestedPlaybackSpeed) /
      std::abs(renderedSpeed);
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
  double playbackStartPosition = 0;
  double fadeSamplePosition = 0;
  size_t fadeSampleCount = 0;
  float lastFadeSample = 0.f;
  ReverseGuard fadeGuard;
  bool varispeedEnabled = false;
  float requestedPlaybackSpeed = 1.f;
  size_t transitionSampleCount = 0;
  size_t transitionRemainingSampleCount = 0;
  size_t inputSamplesUntilOutputSwitch = 0;
  bool renderFollowsPlayback = false;
};

} // namespace breakpoint
} // namespace bikeshed
