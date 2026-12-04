#pragma once

#include <rack.hpp>

namespace bikeshed {
namespace breakpoint {

float getSpeedFromDial(float position);
float getDialPositionFromSpeed(float speed);

struct DelayQuantity : rack::ParamQuantity {
  bool isClockConnected() const;
  float getMinValue() override;
  float getDisplayValue() override;
  void setDisplayValue(float delay) override;
  std::string getUnit() override;
};

struct PlaybackSpeedQuantity : rack::ParamQuantity {
  float getDisplayValue() override;
  void setDisplayValue(float speed) override;
};

} // namespace breakpoint
} // namespace bikeshed
