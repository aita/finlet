# Finlet UI

A UI library with swappable backends: Finlet lays out and draws controls into triangle lists,
and a renderer backend you choose draws them, while a platform backend you choose gives it input,
the clipboard, input methods and windows. It is used from C++, Snakehead and (optionally) CPython.
Its own parts do not use SDL; an optional SDL3 backend is in `backends/sdl3` (`-DFINLET_SDL3=ON`).
An engine can give it its own vector, rectangle and colour types and allocator at build time
(`FINLET_CONFIG_DIR`).

**Status:** step 2 of [the design](docs/design.md) has begun. There are the types, the draw list,
the backend interfaces, the SDL3 backend, the control tree with its layout, and pointer input. No
gestures, keyboard focus, styles, text or widgets yet.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure    # -C Debug with Visual Studio
python tools/check_independent.py             # nothing outside finlet/ is used
```

Private for now; to be published under 0BSD, so all code here is written fresh (see the design's
rules).
