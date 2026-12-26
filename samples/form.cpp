/*
 * A program in C++ whose window is described by a JSON file (finlet/form.hpp).
 *
 *     finlet_form                      the UI below
 *     finlet_form ui.json              one from a file, such as the Python widgets' to_json writes
 *     finlet_form ui.json shot.png     draws it once and saves the picture
 */
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "finlet/app.hpp"
#include "finlet/form.hpp"
#include "finlet/theme.hpp"

namespace {

constexpr const char *example = R"({"format": "finlet.ui", "version": 1, "root": {
    "type": "VBox", "gap": 12, "padding": 24, "anchor": "full", "children": [
        {"type": "Label", "text": "How loud?", "style": {"text_size": 20}},
        {"type": "HBox", "gap": 12, "align": "center", "children": [
            {"type": "Slider", "name": "volume", "value": 40, "max": 100, "step": 1, "grow": 1},
            {"type": "Label", "name": "shown", "text": "40", "min_width": 32}]},
        {"type": "Checkbox", "name": "mute", "text": "Mute"},
        {"type": "Spacer"},
        {"type": "Button", "name": "quit", "text": "Quit", "classes": "primary", "align_self": "end"}]}})";

bool save_picture(finlet::App &app, const char *path) {
    finlet::Vector<std::uint8_t> pixels;
    std::uint32_t width = 0, height = 0;
    if (!app.renderer()->capture(0, pixels, width, height)) return false;
    finlet::Bitmap b(width, height);
    if (!b.write(b.bounds(), pixels, true)) return false;
    const finlet::Vector<std::uint8_t> file = b.encode_png();
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(file.data()), static_cast<std::streamsize>(file.size()));
    return out.good();
}

}  // namespace

int main(int count, char **arguments) {
    std::string text = example;
    if (count > 1) {
        std::ifstream file(arguments[1], std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), {});
    }
    finlet::App app;
    if (!app.open({.title = "A form", .rect = {0, 0, 640, 360}})) return 1;
    finlet::Ui &ui = app.ui();
    ui.tree().set_default_theme(finlet::default_theme(ui.tree().styles()));

    finlet::Form form = finlet::load_form(ui, text);
    if (!form) {
        std::fprintf(stderr, "%s\n", form.error.c_str());
        return 1;
    }
    auto &panel = finlet::make<finlet::Panel>(ui);    // (for the theme's colour)
    app.set_background(panel.color("background"));
    panel.destroy();
    auto &root = finlet::make<finlet::Root>(ui);
    root.add_child(*form.root);
    root.show();

    if (auto *volume = form.get<finlet::Slider>("volume")) {
        auto *shown = form.get<finlet::Label>("shown");
        volume->on_change = [shown](double v) {
            if (shown) shown->set_text(std::to_string(static_cast<int>(v)));
        };
        if (auto *mute = form.get<finlet::Checkbox>("mute"))
            mute->on_change = [volume](bool on) { volume->control().set_disabled(on); };
    }
    if (auto *quit = form.get<finlet::Button>("quit")) quit->on_press = [&app] { app.quit(); };

    if (count > 2) {
        for (int i = 0; i < 3; ++i) {
            app.animate();
            app.step(0.0);
        }
        return save_picture(app, arguments[2]) ? 0 : 1;
    }
    while (app.step()) {}
    return 0;
}
