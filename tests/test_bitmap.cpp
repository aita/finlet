#include <vector>

#include "check.hpp"
#include "finlet/bitmap.hpp"

using namespace finlet;

namespace {

basic::Color at(const Bitmap &b, int x, int y) { return as<basic::Color>(b.pixel(x, y)); }
bool is(basic::Color c, int r, int g, int b, int a, int eps = 1) {
    auto near = [eps](int x, int y) { return x - y <= eps && y - x <= eps; };
    return near(c.r, r) && near(c.g, g) && near(c.b, b) && near(c.a, a);
}

}  // namespace

TEST(bitmap_sizes_and_changes) {
    CHECK(Bitmap(0, 5).pixels().empty());
    CHECK(Bitmap(Bitmap::max_side + 1, 1).pixels().empty());
    Bitmap b(8, 4);
    CHECK((b.take_changed() == PixelRect{0, 0, 8, 4}));
    CHECK(b.changed().empty());
    b.set_pixel(2, 1, rgba8(10, 20, 30, 255));
    b.set_pixel(5, 3, rgba8(10, 20, 30, 255));
    b.set_pixel(-1, 0, rgba8(10, 20, 30, 255));
    CHECK((b.changed() == PixelRect{2, 1, 4, 3}));
    CHECK(is(at(b, 2, 1), 10, 20, 30, 255, 0));
    CHECK(is(at(b, 100, 1), 0, 0, 0, 0));
    b.touch({-5, -5, 1000, 6});
    CHECK((b.changed() == PixelRect{0, 0, 8, 4}));
}

TEST(bitmap_read_and_write) {
    Bitmap b(4, 4);
    std::vector<std::uint8_t> in = {200, 100, 50, 128, 1, 2, 3, 255}, out(8);
    CHECK(b.write({1, 2, 2, 1}, in));
    CHECK(b.read({1, 2, 2, 1}, out));
    for (std::size_t i = 0; i < 8; ++i) CHECK_NEAR(out[i], in[i], 1);
    CHECK(!b.write({3, 2, 2, 1}, in));    // not inside
    CHECK(!b.write({0, 0, 1, 1}, in));    // of another size
    CHECK(!b.read({-1, 0, 2, 1}, out));
}

TEST(bitmap_blend_modes) {
    Bitmap b(1, 1);
    b.clear(rgba8(100, 200, 40));
    b.fill(b.bounds(), rgba8(200, 100, 40, 128));
    CHECK(is(at(b, 0, 0), 150, 150, 40, 255, 2));
    b.clear(rgba8(100, 200, 40));
    b.fill(b.bounds(), rgba8(128, 128, 128), BlendMode::multiply);
    CHECK(is(at(b, 0, 0), 50, 100, 20, 255));
    b.clear(rgba8(100, 200, 40));
    b.fill(b.bounds(), rgba8(255, 0, 0), BlendMode::screen);
    CHECK(is(at(b, 0, 0), 255, 200, 40, 255));
    b.fill(b.bounds(), rgba8(0, 100, 10), BlendMode::add);
    CHECK(is(at(b, 0, 0), 255, 255, 50, 255));
    b.fill(b.bounds(), rgba8(0, 0, 0, 128), BlendMode::erase);
    CHECK_EQ(at(b, 0, 0).a, 127);
    CHECK_EQ(at(b, 0, 0).r, 255);
    b.fill(b.bounds(), rgba8(0, 0, 0, 0), BlendMode::replace);
    CHECK_EQ(at(b, 0, 0).a, 0);
    // Multiplied onto nothing, a colour is itself.
    b.fill(b.bounds(), rgba8(90, 80, 70), BlendMode::multiply);
    CHECK(is(at(b, 0, 0), 90, 80, 70, 255));
}

TEST(bitmap_flood_fill) {
    Bitmap b(9, 9);
    b.clear(rgba8(255, 255, 255));
    for (int i = 0; i < 9; ++i) b.set_pixel(4, i, rgba8(0, 0, 0));
    b.set_pixel(2, 2, rgba8(250, 250, 250));
    b.take_changed();
    CHECK((b.flood_fill(0, 0, rgba8(255, 0, 0)) == PixelRect{0, 0, 4, 9}));
    CHECK(is(at(b, 3, 8), 255, 0, 0, 255));
    CHECK(is(at(b, 2, 2), 250, 250, 250, 255));
    CHECK(is(at(b, 5, 0), 255, 255, 255, 255));
    b.set_pixel(7, 7, rgba8(250, 250, 250));
    b.flood_fill(8, 8, rgba8(0, 0, 255), 10);
    CHECK(is(at(b, 7, 7), 0, 0, 255, 255));
    CHECK(b.flood_fill(9, 0, rgba8(0, 0, 0)).empty());
}

TEST(bitmap_brush) {
    Bitmap b(64, 64);
    b.take_changed();
    Brush hard{rgba8(255, 0, 0)};
    PixelRect r = b.dab(32, 32, 20, hard);
    CHECK((b.changed() == r));
    CHECK(is(at(b, 32, 32), 255, 0, 0, 255));
    CHECK(is(at(b, 40, 32), 255, 0, 0, 255));
    CHECK_EQ(at(b, 44, 32).a, 0);
    b.clear(rgba8(0, 0, 0, 0));
    Brush soft = hard;
    soft.hardness = 0;
    b.dab(32, 32, 20, soft);
    CHECK(at(b, 32, 32).a > 240);
    CHECK(at(b, 37, 32).a > 90 && at(b, 37, 32).a < 160);
    CHECK(at(b, 41, 32).a < 20);
    // Nothing to draw, and nothing that breaks.
    CHECK(b.dab(1.0e30f, 0, 5, hard).empty());
    CHECK(b.dab(5, 5, 0, hard).empty());
    CHECK(b.dab(-50, -50, 5, hard).empty());
}

TEST(bitmap_stroke_does_not_depend_on_its_pieces) {
    Brush brush{rgba8(0, 0, 0)};
    brush.flow = 0.3f;
    brush.spacing = 0.25f;
    Bitmap one(100, 20), many(100, 20);
    float carry = 0;
    one.stroke(10, 10, 8, 90, 10, 8, brush, carry);
    carry = 0;
    for (int i = 0; i < 80; ++i)
        many.stroke(10 + static_cast<float>(i), 10, 8, 11 + static_cast<float>(i), 10, 8, brush, carry);
    int differ = 0;
    for (int x = 0; x < 100; ++x)
        for (int y = 0; y < 20; ++y) differ += !is(at(one, x, y), 0, 0, 0, at(many, x, y).a, 3);
    CHECK_EQ(differ, 0);
    CHECK(at(one, 50, 10).a > 100);
    // Thicker where the pen presses more.
    Bitmap pen(100, 40);
    carry = 0;
    pen.stroke(10, 20, 2, 90, 20, 30, {rgba8(0, 0, 0)}, carry);
    CHECK_EQ(at(pen, 15, 28).a, 0);
    CHECK_EQ(at(pen, 85, 28).a, 255);
}

TEST(bitmap_layers) {
    Bitmap base(10, 10), layer(4, 4);
    base.clear(rgba8(255, 255, 255));
    layer.clear(rgba8(0, 0, 0));
    base.take_changed();
    CHECK((base.blend(layer, layer.bounds(), 8, -2, 0.5f) == PixelRect{8, 0, 2, 2}));
    CHECK(is(at(base, 9, 1), 127, 127, 127, 255));
    CHECK(is(at(base, 9, 2), 255, 255, 255, 255));
    CHECK(base.blend(layer, {10, 10, 3, 3}, 0, 0).empty());
    CHECK(base.blend(base, base.bounds(), 1, 1).empty());
    base.blend(layer, {-1, -1, 2, 2}, 0, 0);    // the part that is there, where it belongs
    CHECK(is(at(base, 1, 1), 0, 0, 0, 255));
    CHECK(is(at(base, 0, 0), 255, 255, 255, 255));
}

TEST(bitmap_png) {
    Bitmap b(5, 3);
    b.set_pixel(1, 1, rgba8(10, 200, 30));
    b.set_pixel(4, 2, rgba8(200, 100, 0, 128));
    auto file = b.encode_png();
    Bitmap back = Bitmap::decode(file);
    CHECK_EQ(back.width(), 5);
    CHECK_EQ(back.height(), 3);
    CHECK(is(at(back, 1, 1), 10, 200, 30, 255, 0));
    CHECK(is(at(back, 4, 2), 200, 100, 0, 128, 2));
    CHECK_EQ(at(back, 0, 0).a, 0);
    file.resize(20);
    CHECK(Bitmap::decode(file).pixels().empty());
    CHECK(Bitmap::decode({}).pixels().empty());
}

TEST(textures_send_what_changed) {
    Textures t;
    auto b = std::make_shared<Bitmap>(16, 16);
    TextureId id = t.add(b, TextureFilter::nearest);
    CHECK(!id.none());
    CHECK(t.add(nullptr).none());
    CHECK(t.bitmap(id) == b);
    Vector<TextureRequest> out;
    t.collect(out);
    CHECK_EQ(out.size(), 1);
    CHECK(out[0].kind == TextureRequest::Kind::create && out[0].filter == TextureFilter::nearest);
    out.clear();
    t.collect(out);
    CHECK(out.empty());
    b->fill({3, 4, 2, 5}, rgba8(255, 0, 0));
    TextureId second = t.add(b);
    t.collect(out);
    CHECK_EQ(out.size(), 2);
    CHECK(out[0].kind == TextureRequest::Kind::update);
    CHECK_EQ(out[0].x, 3);
    CHECK_EQ(out[0].height, 5);
    CHECK_EQ(out[0].pixels[0], 255);
    CHECK_EQ(out[0].row_bytes, 64);
    out.clear();
    *b = Bitmap(8, 8);    // another size: the texture is made again
    CHECK(t.remove(second));
    CHECK(!t.remove(second));
    t.collect(out);
    CHECK_EQ(out.size(), 2);
    CHECK(out[0].kind == TextureRequest::Kind::destroy && out[0].id == second);
    CHECK(out[1].kind == TextureRequest::Kind::create && out[1].width == 8);
    out.clear();
    t.forget_textures();
    t.collect(out);
    CHECK_EQ(out.size(), 1);
}

TEST(a_picture_with_too_many_pixels_is_not_read) {
    const Vector<std::uint8_t> file = Bitmap(20, 10).encode_png();
    CHECK(Bitmap::decode(file, 199).pixels().empty());
    CHECK_EQ(Bitmap::decode(file, 200).width(), 20u);
    // A small file that says it is 16384 x 16384.
    Vector<std::uint8_t> bmp(58);
    bmp[0] = 'B', bmp[1] = 'M', bmp[10] = 54, bmp[14] = 40, bmp[26] = 1, bmp[28] = 24;
    bmp[19] = bmp[23] = 0x40;
    CHECK(Bitmap::decode(bmp).pixels().empty());
}
