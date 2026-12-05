#pragma once

#include <rack.hpp>

namespace bikeshed {
namespace breakpoint {

struct TriggerTiming {
  static unsigned getClockDelayPulseCount(float delay) {
    return delay < 1.f ? 1u : static_cast<unsigned>(delay);
  }

  float getCaptureProgress(bool clockConnected, float delay, float previousCycleSeconds) {
    if (clockConnected && previousCycleSeconds <= 0.f) {
      return static_cast<float>(clockDivider.getClock()) / getClockDelayPulseCount(delay);
    }
    float cycleSeconds = clockConnected ? previousCycleSeconds : delay;
    return cycleSeconds > 0.f ? rack::math::clamp(timer.getTime() / cycleSeconds, 0.f, 1.f) : 0.f;
  }

  bool process(float clockVoltage, bool clockConnected, float syncVoltage,
    float resetVoltage, float delay, float sampleTime) {
    bool sync = syncTrigger.process(syncVoltage);
    bool reset = resetTrigger.process(resetVoltage);
    if (sync || reset) {
      clockDivider.reset();
      timer.reset();
    }

    clockDivider.setDivision(getClockDelayPulseCount(delay));
    bool clockElapsed = clockTrigger.process(clockVoltage) && clockDivider.process();
    bool timeElapsed = timer.process(sampleTime) >= delay;
    bool trigger = reset || (clockConnected ? clockElapsed : timeElapsed);
    if (trigger) {
      clockDivider.reset();
      timer.reset();
    }
    return trigger;
  }

private:
  rack::dsp::SchmittTrigger clockTrigger;
  rack::dsp::SchmittTrigger syncTrigger;
  rack::dsp::SchmittTrigger resetTrigger;
  rack::dsp::ClockDivider clockDivider;
  rack::dsp::Timer timer;
};

} // namespace breakpoint
} // namespace bikeshed
