#include "check.hpp"
#include "finlet/types.hpp"

using namespace finlet;

TEST(rect_contains_is_half_open) {
    Rect r = rect(10, 20, 30, 40);
    CHECK(contains(r, vec2(10, 20)));
    CHECK(contains(r, vec2(39.5f, 59.5f)));
    CHECK(!contains(r, vec2(40, 30)));
    CHECK(!contains(r, vec2(20, 60)));
    CHECK(!contains(r, vec2(9.9f, 30)));
}

TEST(rect_intersect) {
    Rect a = rect(0, 0, 10, 10);
    CHECK(equal(intersect(a, rect(5, 5, 10, 10)), rect(5, 5, 5, 5)));
    CHECK(equal(intersect(a, rect(2, 3, 4, 5)), rect(2, 3, 4, 5)));
    CHECK(is_empty(intersect(a, rect(20, 20, 5, 5))));
    CHECK(is_empty(intersect(a, rect(10, 0, 5, 5))));   // touching edges do not overlap
}

TEST(rect_empty) {
    CHECK(is_empty(rect(0, 0, 0, 5)));
    CHECK(is_empty(rect(0, 0, 5, -1)));
    CHECK(!is_empty(rect(0, 0, 1, 1)));
}

TEST(vector_arithmetic) {
    CHECK(equal(add(vec2(1, 2), vec2(3, 4)), vec2(4, 6)));
    CHECK(equal(sub(vec2(1, 2), vec2(3, 4)), vec2(-2, -2)));
    CHECK(equal(mul(vec2(1, 2), 3), vec2(3, 6)));
}

TEST(conversion_between_types) {
    // The API's types (perhaps the program's) and Finlet's own carry the same values.
    basic::Rect own = as<basic::Rect>(rect(1, 2, 3, 4));
    CHECK(equal(own, rect(1, 2, 3, 4)));
    CHECK(equal(as<Vec2>(basic::Vec2{5, 6}), vec2(5, 6)));
}

TEST(color_hex_round_trips_through_vertex_color) {
    Color c = color_hex(0xFF8000FF);
    CHECK_EQ(vertex_color(c), 0xFF0080FFu);   // opaque: unchanged, R in the low byte
}

TEST(vertex_color_is_premultiplied) {
    CHECK_EQ(vertex_color(color_hex(0x11223344)), 0x440E0905u);   // 0x33 * 0x44 / 255 = 13.6 -> 0x0E
    CHECK_EQ(vertex_color(color_hex(0xFFFFFF00)), 0u);            // transparent: all zero
    CHECK_EQ(vertex_color(rgba8(10, 20, 30)), 0xFF1E140Au);       // alpha defaults to opaque
}

TEST(vertex_color_of_any_channel_type) {
    struct FloatColor { float r = 0, g = 0, b = 0, a = 1; };
    struct ByteColor { unsigned char r = 0, g = 0, b = 0, a = 255; };
    CHECK_EQ(vertex_color(FloatColor{1, 0.5f, 0, 1}), 0xFF0080FFu);
    CHECK_EQ(vertex_color(FloatColor{2, -1, 0, 1}), 0xFF0000FFu);   // clamped to 0..1
    CHECK_EQ(vertex_color(ByteColor{255, 128, 0, 255}), 0xFF0080FFu);
}

TEST(texture_id_kinds) {
    CHECK(TextureId{}.none());
    TextureId own = TextureId::finlet_texture(3);
    CHECK(!own.none());
    CHECK(own.owner == TextureId::Owner::finlet);
    // A program's handle keeps its owner whatever its bits (a tagged pointer).
    TextureId program = TextureId::program_texture(0xB400000012345670u);
    CHECK(program.owner == TextureId::Owner::program);
    CHECK(!(program == TextureId::finlet_texture(0xB400000012345670u)));
    CHECK(!TextureId::program_texture(0).none());
}
