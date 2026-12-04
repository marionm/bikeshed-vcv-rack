#pragma once

#include <cstddef>

namespace bikeshed {
namespace breakpoint {

template<size_t Capacity>
struct PlaybackBuffer {
  float* getSamples() {
    return samples;
  }

  const float* getSamples() const {
    return samples;
  }

  constexpr size_t getCapacity() const {
    return Capacity;
  }

  size_t getRenderedSampleCount() const {
    return renderedSampleCount;
  }

  float getRenderedPlaybackSpeed() const {
    return renderedPlaybackSpeed;
  }

  void setRenderedSampleCount(size_t sampleCount) {
    renderedSampleCount = sampleCount;
  }

  void setRenderedPlaybackSpeed(float playbackSpeed) {
    renderedPlaybackSpeed = playbackSpeed;
  }

  void clear() {
    renderedSampleCount = 0;
  }

  float getSample(size_t sampleIndex) const {
    return samples[sampleIndex];
  }

private:
  float samples[Capacity];
  size_t renderedSampleCount = 0;
  float renderedPlaybackSpeed = 1.f;
};

} // namespace breakpoint
} // namespace bikeshed
