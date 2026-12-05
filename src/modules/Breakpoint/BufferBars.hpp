#pragma once

#include "Breakpoint.hpp"

#include <cmath>

namespace bikeshed {
namespace breakpoint {

struct BufferBars : rack::widget::TransparentWidget {
  Breakpoint* module = nullptr;

  void draw(const DrawArgs& args) override {
    if (!module) {
      drawBars(args);
    }
  }

  void drawLayer(const DrawArgs& args, int layer) override {
    // Rack dims the base layer. Apply the display's brightness curve on layer 1.
    if (module && layer == 1) {
      drawBars(args);
    }
  }

private:
  void drawBars(const DrawArgs& args) {
    constexpr int segments = 12;
    constexpr int previewLitSegments[] = {8, 4};
    float height = rack::mm2px(5.f);
    float rowGap = rack::mm2px(1.f);
    float segmentGap = rack::mm2px(.5f);
    float width = (box.size.x - (segments - 1) * segmentGap) / segments;
    float radius = rack::mm2px(.85f);
    float brightness = rack::settings::rackBrightness;
    NVGcolor fill = nvgRGBA(46, 160, 67, 255.f * (.6f + .4f * brightness));
    NVGcolor track = nvgRGBA(37, 48, 60, 255.f * (.2f + .8f * brightness));
    for (int i = 0; i < 2; ++i) {
      float y = rowGap + i * (height + rowGap);
      long litSegments = module ? std::lround(module->getBufferProgress(i) * segments) : previewLitSegments[i];
      for (int segment = 0; segment < segments; ++segment) {
        float x = segment * (width + segmentGap);
        float leftRadius = segment == 0 ? radius : 0.f;
        float rightRadius = segment == segments - 1 ? radius : 0.f;
        nvgBeginPath(args.vg);
        nvgRoundedRectVarying(args.vg, x, y, width, height,
          leftRadius, rightRadius, rightRadius, leftRadius);
        nvgFillColor(args.vg, segment < litSegments ? fill : track);
        nvgFill(args.vg);
      }
    }
  }
};

} // namespace breakpoint
} // namespace bikeshed
