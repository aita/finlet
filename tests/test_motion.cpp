#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/motion.hpp"
#include "finlet/theme.hpp"
#include "finlet/widgets.hpp"

using namespace controls;

namespace {

struct Page {
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;
    Page() {
        ui.set_window(0, vec2(400, 300), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        root = &make<Root>(ui);
        root->show();
    }
    void frame(double by = 0.0) { ui.frame(now += by); }
    void point(float x, float y) {
        Event e;
        e.type = EventType::pointer_move;
        e.pos = {x, y};
        e.time = now;
        ui.handle(e);
    }
};

bool same(const std::optional<Color> &a, const std::optional<Color> &b) {
    return a.has_value() == b.has_value() && (!a || equal(StyleValue(*a), StyleValue(*b)));
}

}  // namespace

TEST(motion_eases) {
    for (Ease e : {Ease::linear, Ease::in, Ease::out, Ease::in_out, Ease::overshoot, Ease::bounce, Ease::spring}) {
        CHECK_EQ(ease(e, 0.0f), 0.0f);
        CHECK_EQ(ease(e, -1.0f), 0.0f);
        CHECK_EQ(ease(e, 1.0f), 1.0f);
        CHECK_EQ(ease(e, 2.0f), 1.0f);
        // No jumps, and never far outside.
        float last = 0.0f;
        for (int i = 1; i <= 1000; ++i) {
            const float v = ease(e, static_cast<float>(i) / 1000.0f);
            CHECK(v > last - 0.02f && v < last + 0.02f);
            CHECK(v >= 0.0f && v < 1.35f);
            last = v;
        }
    }
    CHECK(ease(Ease::in, 0.5f) < 0.2f && ease(Ease::out, 0.5f) > 0.8f);
    CHECK_EQ(ease(Ease::in_out, 0.5f), 0.5f);
    CHECK(ease(Ease::overshoot, 0.7f) > 1.02f && ease(Ease::spring, 0.33f) > 1.05f);
    CHECK(ease(Ease::bounce, 4.0f / 11.0f) == 1.0f && ease(Ease::bounce, 0.55f) < 0.8f);
}

TEST(motion_of_a_control) {
    Page p;
    auto &b = p.root->add<Button>("b");
    b->set_opacity(0.0f);
    int ended = 0;
    p.ui.animate(b.control(), Moving::opacity, 1.0f, {.seconds = 1.0, .ease = Ease::linear}, [&] { ++ended; });
    p.ui.animate(b.control(), Moving::shift, vec2(100, 20), {.seconds = 1.0, .ease = Ease::linear, .delay = 0.5});
    p.frame(5.0);    // (it begins with the next frame, however long the program slept)
    CHECK_EQ(b->opacity(), 0.0f);
    CHECK(p.ui.animating());
    p.frame(0.5);
    CHECK_EQ(b->opacity(), 0.5f);
    CHECK_EQ(as<basic::Vec2>(b->shift()).x, 0.0f);
    p.frame(0.5);
    CHECK_EQ(b->opacity(), 1.0f);
    CHECK_EQ(as<basic::Vec2>(b->shift()).x, 50.0f);
    CHECK_EQ(ended, 1);
    // It is hit where it is drawn.
    const auto r = as<basic::Rect>(b->rect()), seen = as<basic::Rect>(b->window_rect());
    CHECK(seen.x == r.x + 50.0f && seen.y == r.y + 10.0f);
    p.point(seen.x + seen.w - 1.0f, seen.y + 1.0f);
    CHECK((b->states() & state::hover) != 0);
    // Another one for the same takes over from there.
    p.ui.animate(b.control(), Moving::shift, vec2(0, 0), {.seconds = 1.0, .ease = Ease::linear});
    p.frame();
    CHECK_EQ(as<basic::Vec2>(b->shift()).x, 50.0f);
    p.frame(0.5);
    CHECK_EQ(as<basic::Vec2>(b->shift()).x, 25.0f);
    p.frame(0.6);
    CHECK_EQ(as<basic::Vec2>(b->shift()).x, 0.0f);
    p.frame(1.0);
    CHECK(!p.ui.animating());
}

TEST(motion_steps) {
    Page p;
    auto &b = p.root->add<Button>("b");
    std::vector<float> way;
    int ended = 0;
    const Motion twice{.seconds = 1.0, .ease = Ease::linear, .times = 2, .back = true};
    p.ui.animate(b.control(), twice, [&](float t) { way.push_back(t); }, [&] { ++ended; });
    p.frame();
    for (int i = 0; i < 5; ++i) p.frame(0.5);
    CHECK((way == std::vector<float>{0.0f, 0.5f, 1.0f, 0.5f, 0.0f}));
    CHECK_EQ(ended, 1);

    // For ever, until it is stopped.
    way.clear();
    const auto run = p.ui.animate(b.control(), {.seconds = 1.0, .ease = Ease::linear, .times = 0}, [&](float t) { way.push_back(t); });
    p.frame();
    p.frame(0.25);
    p.frame(1.0);
    CHECK((way == std::vector<float>{0.0f, 0.25f, 0.25f}));
    CHECK(p.ui.stop_animation(run) && !p.ui.stop_animation(run));
    p.frame(1.0);
    CHECK_EQ(way.size(), std::size_t{3});

    // One that ends its control, or itself, or begins another.
    way.clear();
    std::uint64_t own = 0;
    own = p.ui.animate(b.control(), {.seconds = 1.0}, [&](float) { p.ui.stop_animation(own); }, [&] { ++ended; });
    p.ui.animate(b.control(), {.seconds = 0.0}, {}, [&] {
        p.ui.animate(b.control(), {.seconds = 1.0}, [&](float t) {
            way.push_back(t);
            b.destroy();
        });
    });
    p.frame();
    p.frame(0.1);
    p.frame(2.0);
    CHECK_EQ(way.size(), std::size_t{1});
    CHECK_EQ(ended, 1);
    CHECK(!p.ui.animating());
}

TEST(motion_may_be_off) {
    Page p;
    p.ui.set_motion(false);
    auto &b = p.root->add<Button>("b");
    int ended = 0, steps = 0;
    p.ui.animate(b.control(), Moving::scale, 2.0f, {.seconds = 10.0, .delay = 3.0}, [&] { ++ended; });
    p.ui.animate(b.control(), {.times = 0}, [&](float t) { steps += t == 0.0f; });
    p.frame();
    CHECK(b->scale() == 2.0f && ended == 1 && steps == 1);
    CHECK(!p.ui.animating());
    const auto resting = b->color_now(style::background);
    p.point(5, 5);
    p.frame();
    CHECK(same(b->color_now(style::background), *b->style(style::background).get<Color>()));
    CHECK(!same(b->color_now(style::background), resting));
}

TEST(motion_colours_between_states) {
    Page p;
    auto &b = p.root->add<Button>("button");
    b->set_style(style::transition, 1.0f);
    // What it is made with does not change before the user's eyes.
    b.set_state("checked", true);
    p.frame();
    CHECK(!p.ui.animating());
    b.set_state("checked", false);
    p.frame(1.0);
    p.frame(2.0);
    CHECK(!p.ui.animating());

    const auto still = b->color_now(style::background);
    p.point(5, 5);
    const auto goal = b->style(style::background).get<Color>();
    CHECK(goal && !same(still, *goal));
    p.frame(60.0);    // (the program slept)
    CHECK(same(b->color_now(style::background), still));
    CHECK(p.ui.animating());
    p.frame(0.5);
    const auto half = b->color_now(style::background);
    CHECK(!same(half, still) && !same(half, *goal));
    // Half way back takes half as long.
    p.point(390, 290);
    p.frame(0.0);
    CHECK(same(b->color_now(style::background), half));
    p.frame(0.51);
    CHECK(same(b->color_now(style::background), still));
    p.frame(0.1);
    CHECK(!p.ui.animating());

    // One that nobody saw change is as it is.
    b->set_visible(false);
    p.frame();
    b.set_state("checked", true);
    b->set_visible(true);
    p.frame(0.1);
    b->set_visible(false);
    b.set_state("checked", false);
    p.frame(0.1);
    p.frame(0.1);
    b->set_visible(true);
    p.frame(0.1);
    CHECK(same(b->color_now(style::background), still));
}
