/* An engine that hands its own Ui to its scripts (embed.hpp): it has the windows and the frames, the
   scripts the controls. */
#include "embed.hpp"

#include "finlet.h"

#include <vector>

#include "check.hpp"

using namespace finlet;

namespace {
std::vector<int> closed;
int frames = 0;
double time_seen = 0.0;
int on_app(int what, int window) {
    if (what == FIN_APP_CLOSED) closed.push_back(window);
    if (what == FIN_APP_FRAME) {
        ++frames;
        time_seen = fin_now();
    }
    return 0;
}
}  // namespace

TEST(the_c_functions_work_on_an_engines_ui) {
    CHECK(fin_window_exists(0) == 0);
    {
        Ui ui;
        CHECK(use_for_c(&ui));
        CHECK(!use_for_c(&ui));
        fin_callbacks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, on_app);
        ui.set_window(3, vec2(100.0f, 50.0f), 1.0f);
        CHECK(fin_window_exists(3) == 1 && fin_window_exists(0) == 0);
        CHECK(fin_window_size(3).x == 100.0f);
        // The engine's windows are not the scripts' to open or close, nor are its frames.
        CHECK(fin_window_open("", 0, 0, 10, 10, 0, 0) == 0 && fin_window_close(3) == 0);
        CHECK(fin_step(0.0) == 0 && fin_test_frame(1.0) == 0);
        CHECK(fin_open_test(10, 10, 1) == 0);

        long long box = fin_control_new(FIN_LAYOUT_PLACE, 0, 0);
        CHECK(ui.tree().get({static_cast<std::uint32_t>(box), static_cast<std::uint32_t>(box >> 32)}) != nullptr);
        frame_for_c(2.5);
        ui.frame(2.5);
        CHECK(frames == 1 && time_seen == 2.5);
        ui.forget_window(3);
        window_closed_for_c(3);
        CHECK(closed == std::vector<int>{3});
        // The Ui lives on without the scripts, and calls none of them.
        Control &own = ui.tree().create(LayoutKind::place);
        CHECK(fin_shortcut('s', 0, finlet::mod_ctrl, 0, 1) != 0);
        long long inside = fin_control_new(FIN_LAYOUT_PLACE, FIN_CALL_DRAW, 0);
        CHECK(fin_control_add(box, inside, -1) == 1);
        CHECK(use_for_c(nullptr));
        CHECK(ui.tree().get(own.id()) == &own);
        CHECK(ui.tree().get({static_cast<std::uint32_t>(box), static_cast<std::uint32_t>(box >> 32)}) == nullptr);
        ui.frame(3.0);
        CHECK(fin_control_exists(box) == 0 && fin_now() == 0.0);
        frame_for_c(3.0);
        window_closed_for_c(3);
        CHECK(frames == 1 && closed.size() == 1);
    }
    fin_callbacks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
}

TEST(scripts_may_end_while_an_engines_ui_draws) {
    Ui ui;
    CHECK(use_for_c(&ui));
    ui.set_window(0, vec2(100.0f, 50.0f), 1.0f);
    fin_callbacks(nullptr, nullptr, nullptr, [](long long, long long, float, float, int) { fin_end(); }, nullptr, nullptr,
                  nullptr, on_app);
    const long long box = fin_control_new(FIN_LAYOUT_PLACE, FIN_CALL_DRAW, 0);
    const ControlId id{static_cast<std::uint32_t>(box), static_cast<std::uint32_t>(box >> 32)};
    CHECK(fin_root_add(box, 0));
    frames = 0;
    frame_for_c(1.0);
    ui.frame(1.0);
    CHECK(frames == 1 && !fin_control_exists(box) && ui.tree().get(id));    // (until the next frame)
    frame_for_c(2.0);
    CHECK(frames == 1 && !ui.tree().get(id));
    ui.frame(2.0);
    CHECK(use_for_c(&ui) && use_for_c(nullptr));
    fin_callbacks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
}
