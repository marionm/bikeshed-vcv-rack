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

  size_t getTransitionRemainingSampleCount() const {
    return transitionRemainingSampleCount;
  }

  float getTransitionProgress() const {
    return 1.f - static_cast<float>(transitionRemainingSampleCount) /
      transitionSampleCount;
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
  }

  void startPlayback(size_t transitionSampleLimit, size_t inputLatencySampleCount) {
    fadeBufferIndex = playbackBufferIndex;
    fadeSampleIndex = playbackSampleIndex;
    transitionSampleCount = fadeBufferIndex >= 0 &&
      fadeSampleIndex < buffers[fadeBufferIndex].getRenderedSampleCount()
      ? std::min(transitionSampleLimit,
        buffers[fadeBufferIndex].getRenderedSampleCount() - fadeSampleIndex)
      : 0;
    playbackBufferIndex = renderBufferIndex;
    playbackSampleIndex = 0;
    transitionRemainingSampleCount = transitionSampleCount;
    pendingRenderBufferIndex = 1 - renderBufferIndex;
    inputSamplesUntilOutputSwitch = inputLatencySampleCount;
  }

  bool advanceOutputSwitch() {
    if (!isOutputSwitchPending() || inputSamplesUntilOutputSwitch == 0) {
      return false;
    }
    return --inputSamplesUntilOutputSwitch == 0;
  }

  void completeOutputSwitch() {
    renderBufferIndex = pendingRenderBufferIndex;
    pendingRenderBufferIndex = -1;
    getRenderBuffer().clear();
  }

  float readPlaybackSample(size_t activeRenderSampleCount) {
    size_t availableSampleCount = getAvailableSampleCount(
      playbackBufferIndex, activeRenderSampleCount);
    if (playbackBufferIndex < 0 || playbackSampleIndex >= availableSampleCount) {
      return 0.f;
    }
    return buffers[playbackBufferIndex].getSample(playbackSampleIndex++);
  }

  float readFadeSample() {
    if (fadeBufferIndex < 0 || transitionRemainingSampleCount == 0) {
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
};

} // namespace breakpoint
} // namespace bikeshed
