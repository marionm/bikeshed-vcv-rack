#pragma once

#include "PlaybackBuffer.hpp"

#include <algorithm>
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

  size_t getPlaybackSampleIndex() const {
    return playbackSampleIndex;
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
    return (playbackBufferIndex >= 0 && playbackSampleIndex <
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
      playbackSampleIndex == buffers[playbackBufferIndex].getRenderedSampleCount() &&
      buffers[playbackBufferIndex].getRenderedPlaybackSpeed() ==
        getRenderBuffer().getRenderedPlaybackSpeed();
    fadeBufferIndex = playbackBufferIndex;
    fadeSampleIndex = playbackSampleIndex;
    transitionSampleCount = fadeBufferIndex >= 0 &&
      fadeSampleIndex < buffers[fadeBufferIndex].getRenderedSampleCount()
      ? std::min(transitionSampleLimit,
        getAvailableFadeSampleCount() - fadeSampleIndex)
      : 0;
    if (transitionSampleCount == 1) {
      transitionSampleCount = 0;
    }
    playbackBufferIndex = renderBufferIndex;
    playbackSampleIndex = 0;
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
    if (playbackSampleIndex >= availableSampleCount) {
      return 0.f;
    }
    return buffers[playbackBufferIndex].getSample(playbackSampleIndex++);
  }

  float readFadeSample() {
    if (fadeSampleIndex >= getAvailableFadeSampleCount()) {
      return 0.f;
    }
    return buffers[fadeBufferIndex].getSample(fadeSampleIndex++);
  }

  void advanceTransition() {
    if (transitionRemainingSampleCount == 0) {
      return;
    }
    if (--transitionRemainingSampleCount == 0) {
      fadeBufferIndex = -1;
      fadeSampleIndex = 0;
      transitionSampleCount = 0;
    }
  }

private:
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
  size_t playbackSampleIndex = 0;
  size_t fadeSampleIndex = 0;
  size_t transitionSampleCount = 0;
  size_t transitionRemainingSampleCount = 0;
  size_t inputSamplesUntilOutputSwitch = 0;
  bool renderFollowsPlayback = false;
};

} // namespace breakpoint
} // namespace bikeshed
