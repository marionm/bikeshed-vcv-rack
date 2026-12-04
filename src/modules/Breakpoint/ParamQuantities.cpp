#include "ParamQuantities.hpp"
#include "Breakpoint.hpp"

#include <algorithm>
#include <cmath>

using namespace rack;

namespace bikeshed {
namespace breakpoint {

float getSpeedFromDial(float position) {
  float magnitude = std::exp2(6.f * std::abs(position) - 3.f);
  return position < 0.f ? -magnitude : magnitude;
}

float getDialPositionFromSpeed(float speed) {
  float magnitude = clamp(std::abs(speed), 0.125f, 8.f);
  float position = (std::log2(magnitude) + 3.f) / 6.f;
  // Keep -1/8x on the reverse side of noon.
  return speed < 0.f ? -std::max(position, 1e-7f) : position;
}

bool DelayQuantity::isClockConnected() const {
  return module && module->inputs[Breakpoint::CLOCK_INPUT].isConnected();
}

float DelayQuantity::getMinValue() {
  return isClockConnected() ? 1.f : ParamQuantity::getMinValue();
}

float DelayQuantity::getDisplayValue() {
  float delay = getValue();
  return isClockConnected() ? TriggerTiming::getClockDelayPulseCount(delay) : delay;
}

void DelayQuantity::setDisplayValue(float delay) {
  setImmediateValue(isClockConnected() ? std::round(delay) : delay);
}

std::string DelayQuantity::getUnit() {
  if (!isClockConnected()) {
    return ParamQuantity::getUnit();
  }
  return getDisplayValue() == 1.f ? " pulse" : " pulses";
}

float PlaybackSpeedQuantity::getDisplayValue() {
  return getSpeedFromDial(getValue());
}

void PlaybackSpeedQuantity::setDisplayValue(float speed) {
  setImmediateValue(getDialPositionFromSpeed(speed));
}

} // namespace breakpoint
} // namespace bikeshed
