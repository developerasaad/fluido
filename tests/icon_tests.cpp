// Port of the upstream icon.rs unit test (every_icon_draws_something).

#include "test_harness.hpp"

#include <fluido/icon.hpp>

#include <string>

using namespace fluido;

FLUIDO_TEST(icon, every_icon_draws_something) {
    for (const Icon icon : all_icons()) {
        const IconRaster r = rasterize_icon(icon, 48);
        std::size_t covered = 0;
        for (const std::uint8_t v : r.data) {
            if (v > 64) {
                ++covered;
            }
        }
        FLUIDO_EXPECT(covered > 30);
        if (covered <= 30) {
            std::printf("  %s is nearly empty (%zu)\n",
                        std::string(icon_name(icon)).c_str(), covered);
        }
    }
}
