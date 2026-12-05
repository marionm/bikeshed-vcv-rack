#pragma once

#include "Breakpoint.hpp"

#include <algorithm>

namespace bikeshed {
namespace breakpoint {

struct BufferBars : rack::widget::TransparentWidget {
  Breakpoint* module = nullptr;

  void draw(const DrawArgs& args) override {
    float height = rack::mm2px(4.f);
    float radius = rack::mm2px(.85f);
    for (int i = 0; i < 2; ++i) {
      float y = i * (box.size.y - height);
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, 0.f, y, box.size.x, height, radius);
      nvgFillColor(args.vg, nvgRGB(37, 48, 60));
      nvgFill(args.vg);

      float width = module ? box.size.x * module->getBufferProgress(i) : 0.f;
      if (width > 0.f) {
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, 0.f, y, width, height, std::min(radius, width * .5f));
        nvgFillColor(args.vg, nvgRGB(110, 202, 204));
        nvgFill(args.vg);
      }
    }
  }
};

} // namespace breakpoint
} // namespace bikeshed
