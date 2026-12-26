/* The smallest program in C++. (README.md shows it.) */
#include "finlet/app.hpp"
#include "finlet/widgets.hpp"

int main() {
    finlet::App app;
    if (!app.open({.title = "Hello", .rect = {0, 0, 400, 200}})) return 1;

    auto &root = finlet::make<finlet::Root>(app.ui());
    auto &center = root.add<finlet::Center>();
    center->set_anchor(finlet::Anchor::full());
    auto &box = center.add<finlet::VBox>(finlet::FlexOptions{.gap = 8.0f});
    auto &label = box.add<finlet::Label>("Nothing yet");
    box.add<finlet::Button>("Press", [&label] { label.set_text("Pressed"); });
    root.show();

    while (app.step()) {}
}
