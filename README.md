# Finlet UI

A UI library with swappable backends: Finlet lays out and draws controls into triangle lists,
and a renderer backend you choose draws them, while a platform backend you choose gives it input,
the clipboard, input methods and windows. Programs are written in Python, compiled by Snakehead or
run by CPython from the same source, or in C++, or in anything that calls C.

It has a windowing library of its own (Windows, and Linux by X11, with input methods, pens and any
number of windows) and renderers for OpenGL 3.3, Direct3D 11 and Vulkan. Its own parts do not use SDL; an
optional SDL3 backend is in `backends/sdl3` (`-DFINLET_SDL3=ON`). An engine can give it its own
vector, rectangle and colour types and allocator at build time (`FINLET_CONFIG_DIR`).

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

[docs/python.md](docs/python.md) is the guide for programs, and `python/samples` has a gallery of the
widgets and a sketch pad (layers, a pen's pressure, undo, files, a second window). The
[design](docs/design.md) says how it is made, and what is left.

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure    # -C Debug with Visual Studio
python tools/check_independent.py             # nothing outside finlet/ is used
```

For Python programs, `python/build` gets the library `finlet_c`, and with `FINLET_PYTHON=ON`
CPython's module (which needs `pip install cffi`; Python 3.12 or later):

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

Private for now; to be published under 0BSD, so all code here is written fresh (see the design's
rules).
