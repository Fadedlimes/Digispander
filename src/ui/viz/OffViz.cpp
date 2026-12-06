#include "VizModule.h"

namespace expander {

namespace {
class OffViz : public VizModule {
public:
    const char* id() const override { return "off"; }
    const char* name() const override { return "OFF"; }
    const char* description() const override { return "MINIMAL IDLE BASELINE"; }
    bool includeInAutoDefault() const override { return false; }
    void render(VizCanvas& c) const override {
        const int cy = c.height() / 2;
        for (int x = 0; x < c.width(); x += 2) c.ditherPx(x, cy);
    }
};
}  // namespace

std::unique_ptr<VizModule> makeOffViz() { return std::unique_ptr<VizModule>(new OffViz()); }

}  // namespace expander