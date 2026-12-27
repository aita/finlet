# Finlet UI

A UI library with swappable backends: Finlet lays out and draws controls into triangle lists,
and a renderer backend you choose draws them, while a platform backend you choose gives it input,
the clipboard, input methods and windows. Programs are written in Python, compiled by Snakehead or
run by CPython from the same source, or in C++, or in anything that calls C.

It has a windowing library of its own (Windows, and Linux by X11 or Wayland, with input methods, pens and any
number of windows) and renderers for OpenGL 3.3, Direct3D 11 and Vulkan. Its own parts do not use SDL; an
optional SDL3 backend is there for programs that have SDL (`-DFINLET_SDL3=ON`). An engine can give it its own
vector, rectangle and colour types and allocator at build time (`FINLET_CONFIG_DIR`).

The same small program in the three languages. In Python:

```python
import finlet as ui


def main() -> None:
    app = ui.App("Hello", 400.0, 200.0)
    label = ui.Label("Nothing yet")

    def press() -> None:
        label.text = "Pressed"

    app.root.add(
        ui.Center()
        .options(anchor="full")
        .add(ui.VBox(gap=8.0).add(label, ui.Button("Press", press)))
    )
    app.run()


if __name__ == "__main__":
    main()
```

In C++ (`samples/hello.cpp`; link `finlet::app`):

```cpp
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
```

In C (`samples/hello.c`; link `finlet_c`):

```c
#include <stdio.h>

#include "finlet.h"

static long long label;

/* What the user did with a widget. */
static void told(long long control, long long user, int what, double a, double b, const char *text) {
    (void)control, (void)user, (void)a, (void)b, (void)text;
    if (what == FIN_TOLD_PRESS) fin_widget_set_text(label, "text", "Pressed");
}

int main(void) {
    if (!fin_open("Hello", 400, 200, FIN_RENDERER_AUTO)) {
        fprintf(stderr, "%s\n", fin_error());
        return 1;
    }
    fin_widget_callback(told);

    long long center = fin_control_new(FIN_LAYOUT_CENTER, 0, 0);
    long long box = fin_control_new(FIN_LAYOUT_FLEX, 0, 0);
    long long button = fin_widget_new("Button", 0, 0);
    label = fin_widget_new("Label", 0, 0);
    fin_widget_set_text(label, "text", "Nothing yet");
    fin_widget_set_text(button, "text", "Press");
    fin_set(box, FIN_DIRECTION, 1, 0, 0, 0);    /* a column */
    fin_style_set_number(box, fin_name("gap"), 8);
    fin_control_add(box, label, -1);
    fin_control_add(box, button, -1);
    fin_control_add(center, box, -1);
    fin_set(center, FIN_ANCHOR, 0, 0, 1, 1);    /* all of the window */
    fin_root_add(center, 0);

    while (fin_step(-1)) {}
    fin_end();
    return 0;
}
```

`samples/form.cpp` reads its window from a JSON file, which the Python widgets can write.
The build below makes the samples too: `finlet_hello`, `finlet_hello_c` and `finlet_form`.

[docs/python.md](https://github.com/aita/finlet/blob/main/docs/python.md) is the guide for programs, and `python/samples` has a gallery of the
widgets and a sketch pad (layers, a pen's pressure, undo, files, a second window). The
[design](https://github.com/aita/finlet/blob/main/docs/design.md) says how it is made, and what is left.

## What is where

| Folder | |
|---|---|
| `include/finlet` | every C++ header for programs |
| `src` | the library: drawing, text, controls, layout, input, styles; and `app.cpp`, which joins a window system, a renderer and a `Ui` |
| `backends` | what works on a system or a graphics API: `platform_*.cpp` for windows and input, `renderer_*.cpp` for drawing |
| `capi` | the C API, and `embed.hpp` for an engine that has a `Ui` of its own |
| `python` | the widgets in typed Python, their samples and tests |
| `samples` | small programs in C++ and C |
| `tests` | all C++ tests |

The core needs nothing but `finlet::finlet`. These headers need more:

| Header | CMake target | Option |
|---|---|---|
| `window.hpp` | `finlet::window` | `FINLET_WINDOW` (on) |
| `renderers.hpp` | `finlet::renderers` | `FINLET_RENDERERS` (on) |
| `app.hpp` | `finlet::app` | both of these |
| `sdl3.hpp` | `finlet::sdl3`, and SDL3 | `FINLET_SDL3` (off) |

## Install for Python

Finlet is not on PyPI yet. From a checkout, with a C++20 compiler and CPython 3.12 or later:

```bash
pip install .
```

The distribution is called `finlet-ui`, and programs `import finlet`. This is for CPython; a program
compiled by Snakehead uses the build below.

To make wheels for others (one for each system, for CPython 3.12 and later):

```bash
python -m cibuildwheel                  # with every renderer; on Linux it needs Docker or Podman
python tools/test_wheel.py              # the Python tests, on the Finlet that is installed
```

`pip install .` has the Vulkan renderer where Vulkan's headers are found (the Vulkan SDK).

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure    # -C Debug with Visual Studio
python tools/check_independent.py             # nothing outside finlet/ is used
```

To work on the Python package without installing it, `python/build` gets the library `finlet_c`, and
with `FINLET_PYTHON=ON` CPython's module (which needs `pip install cffi`; Python 3.12 or later):

```bash
cmake -S . -B build/python -DFINLET_PYTHON=ON -DFINLET_TESTS=OFF
cmake --build build/python --config Release
```

Then a program runs either way:

```bash
cd python/samples
snakehead run gallery.py                                   # reads snakehead.build beside it
PYTHONPATH="..;../build" python gallery.py                 # a colon outside Windows
```

### For a browser

A program compiled by Snakehead also runs on a web page, on one canvas by WebGL 2. This needs
[Emscripten](https://emscripten.org) (`emcmake` and `em++` on PATH):

```bash
emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release -DFINLET_TESTS=OFF
cmake --build build/web --target finlet_c           # into python/build/web
python tools/build_web.py python/samples/gallery.py -o build/page --serve 8000
```

`build/page` then has the page, to put on any web server.

## Licence

[0BSD](https://github.com/aita/finlet/blob/main/LICENSE): use it for anything, without attribution. `third_party/stb` is not Finlet's own; it is
public domain or MIT, as [its licence](https://github.com/aita/finlet/blob/main/third_party/stb/LICENSE) says.
