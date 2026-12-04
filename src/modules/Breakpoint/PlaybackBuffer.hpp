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

  float readSample(double samplePosition, size_t availableSampleCount) const {
    size_t sampleIndex = static_cast<size_t>(samplePosition);
    float sample = samples[sampleIndex];
    if (samplePosition == sampleIndex || sampleIndex + 1 >= availableSampleCount) {
      return sample;
    }
    return sample + (samples[sampleIndex + 1] - sample) *
      static_cast<float>(samplePosition - sampleIndex);
  }

private:
  float samples[Capacity];
  size_t renderedSampleCount = 0;
  float renderedPlaybackSpeed = 1.f;
};

} // namespace breakpoint
} // namespace bikeshed
