/* Which types and allocator this build of the tests runs with. */
#include <type_traits>

#include "check.hpp"
#include "finlet/draw.hpp"

using namespace finlet;

#if defined(FINLET_USE_CONFIG)

TEST(config_types_are_the_programs) {
    CHECK((std::is_same_v<Vec2, foreign::Point>));
    CHECK((std::is_same_v<Rect, foreign::Box>));
    CHECK((std::is_same_v<Edges, foreign::Margins>));
    CHECK((std::is_same_v<Color, foreign::Rgba>));
    // The protocol stays Finlet's own.
    CHECK(sizeof(Vertex) == 20);
}

TEST(config_allocator_is_used_and_balanced) {
    std::size_t before_live = foreign::live_bytes;
    std::size_t before_count = foreign::allocations;
    {
        DrawList dl;
        dl.fill_rounded_rect(rect(0, 0, 40, 20), 6, rgba8(1, 2, 3));
        CHECK(foreign::allocations > before_count);
        CHECK(foreign::live_bytes > before_live);
    }
    CHECK_EQ(foreign::live_bytes, before_live);
}

TEST(config_float_colour) {
    CHECK_NEAR(rgba8(255, 0, 0).r, 1.0, 1e-6);
    CHECK_NEAR(color_hex(0x00000080).a, 128.0 / 255.0, 1e-6);
}

#else

TEST(default_types_are_finlets) {
    CHECK((std::is_same_v<Vec2, basic::Vec2>));
    CHECK((std::is_same_v<Rect, basic::Rect>));
    CHECK((std::is_same_v<Edges, basic::Edges>));
    CHECK((std::is_same_v<Color, basic::Color>));
}

#endif
