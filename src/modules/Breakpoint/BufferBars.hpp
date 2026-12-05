#pragma once

#include "Breakpoint.hpp"

#include <algorithm>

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
    float height = rack::mm2px(4.f);
    float radius = rack::mm2px(.85f);
    float brightness = rack::settings::rackBrightness;
    NVGcolor fill = nvgRGBA(46, 160, 67, 255.f * (.6f + .4f * brightness));
    NVGcolor track = nvgRGBA(37, 48, 60, 255.f * (.2f + .8f * brightness));
    for (int i = 0; i < 2; ++i) {
      float y = i * (box.size.y - height);
      nvgBeginPath(args.vg);
      nvgRoundedRect(args.vg, 0.f, y, box.size.x, height, radius);
      nvgFillColor(args.vg, track);
      nvgFill(args.vg);

      float width = module ? box.size.x * module->getBufferProgress(i) : 0.f;
      if (width > 0.f) {
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, 0.f, y, width, height, std::min(radius, width * .5f));
        nvgFillColor(args.vg, fill);
        nvgFill(args.vg);
      }
    }
  }
};

} // namespace breakpoint
} // namespace bikeshed
