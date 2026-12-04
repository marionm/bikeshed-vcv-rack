#pragma once

#include <algorithm>
#include <cstddef>

namespace bikeshed {
namespace breakpoint {

struct ReverseGuard {
  static constexpr size_t capacity = 256;
  float samples[capacity] = {};
  size_t sampleCount = 0;

  float readSample(double samplePosition, float firstBufferSample) const {
    double guardPosition = samplePosition + sampleCount;
    size_t index = static_cast<size_t>(guardPosition);
    float next = index + 1 < sampleCount ? samples[index + 1] : firstBufferSample;
    return samples[index] + (next - samples[index]) * static_cast<float>(guardPosition - index);
  }
};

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
    reverseGuard.sampleCount = 0;
  }

  void copyReverseGuardFrom(const PlaybackBuffer& previous) {
    reverseGuard.sampleCount = std::min(previous.renderedSampleCount, size_t{ReverseGuard::capacity});
    std::copy_n(previous.samples + previous.renderedSampleCount - reverseGuard.sampleCount,
      reverseGuard.sampleCount, reverseGuard.samples);
  }

  const ReverseGuard& getReverseGuard() const {
    return reverseGuard;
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
  ReverseGuard reverseGuard;
  size_t renderedSampleCount = 0;
  float renderedPlaybackSpeed = 1.f;
};

} // namespace breakpoint
} // namespace bikeshed
