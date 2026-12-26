# Finlet UI: design

Finlet is a UI library that a program or an engine puts its own drawing, windows and types under.
This document tells its rules, its parts, and why they are as they are.

## Rules

1. **Nothing from outside.** No header, module or build file of an engine or of Snakehead is read.
   `tools/check_independent.py` checks it.
2. **Our own code only.** Finlet will be published under 0BSD, which carries no attribution. So no
   code is copied from other projects (Dear ImGui, Godot, …), even under MIT: ideas are taken and
   written fresh. Third-party code that is used as it is goes under `third_party/`, with its
   licence beside it.
3. **The engine core's C++ rules.** C++20, no exceptions thrown or caught, no RTTI, so that an
   engine built that way can embed it.
4. **One thread.** Finlet is called from the thread that runs its frame. Backends are called from
   that thread too.
5. **No SDL in Finlet's own parts.** The core, Finlet's windowing library and
   its OpenGL renderer do not use SDL: windows and input come from that library (below), written
   on each system's API. SDL is one optional backend among others (`backends/*_sdl3.cpp`, built with
   `FINLET_SDL3=ON`), for programs that already use SDL; nothing else depends on it.

## The program's own types

An engine that embeds Finlet need not convert its vectors, rectangles and colours: it gives Finlet
its own, at build time, in the way of Dear ImGui's `imconfig.h`. It points `FINLET_CONFIG_DIR` at a
directory holding `finlet_config.hpp`, which may define:

| Macro | Must have |
|---|---|
| `FINLET_VEC2` | floating-point `x`, `y`; `T{x, y}` |
| `FINLET_RECT` | floating-point `x`, `y`, `w`, `h`; `T{x, y, w, h}` |
| `FINLET_EDGES` | floating-point `left`, `top`, `right`, `bottom`; `T{l, t, r, b}` |
| `FINLET_COLOR` | `r`, `g`, `b`, `a` of one arithmetic type: 8-bit integers (0..255) or floating point (0..1), straight alpha |
| `FINLET_ALLOC`, `FINLET_FREE` | the allocator for all of Finlet's own containers (both or neither) |

What is not defined stays Finlet's own (`finlet::basic`). Concepts in `types.hpp` check each type,
and Finlet reads and writes only their fields, through free functions (`vec2`, `rect`, `add`,
`intersect`, `vertex_color`, …), never their methods or operators.
A program without a config, the CPython binding among them, depends on nothing.

What a backend reads stays Finlet's own in every configuration (`basic::Vec2` and `basic::Rect`
in `Vertex`, `DrawCmd` and `Event`; the 20-byte vertex), so one backend works with any program's
types. Jobs are not injected here: when the core gains parallel work, it takes a job interface at
run time.

CI builds and runs the tests twice: with Finlet's own types, and with `tests/foreign/`'s config
(double-precision vectors and rectangles, a float colour, a counting allocator).

## Layers

| Layer | In | Contents |
|---|---|---|
| core | C++ (`include/finlet`, `src`) | types, draw lists, texture requests, events; then the control tree, layout, hit testing, pointer/focus/drag state, event routing, style matching, text layout and the font atlas |
| widgets | C++ for most (`widget.hpp` and on), typed Python for all | widget behaviour and drawing, themes, the immediate-mode layer. Compiled by Snakehead for engines and the web, and run as they are on CPython |
| bindings | C (`capi`) | the core for other languages: Snakehead's and CPython's both use it; CPython's is optional |
| backends | C++ | a renderer and a platform, chosen by the program |

## Backends

Finlet never names a graphics API or a windowing library. A program gives it two objects
(`include/finlet/backend.hpp`):

- **Renderer**: draws one `Frame` a frame: the texture changes, then one `DrawData` per window
  (`include/finlet/draw.hpp`).
- **Platform**: the clipboard, the cursor's shape, text input for input methods (with the kind of
  text and the caret rectangle, so the candidate window and an on-screen keyboard fit), windows,
  the screen's work area, opening links, and waking an idle loop. What it can do with windows it
  states in `PlatformCapabilities`.

Input goes the other way: the platform side pushes `Event`s (`include/finlet/input.hpp`) into
Finlet as they come. Answers a platform may only give later come the same way: Finlet asks for
the clipboard's text with `request_clipboard_text`, and the text arrives as a `clipboard_text`
event (at once on a desktop; after the user allows it in a browser). Pictures go the same way, as
the bytes of picture files: Finlet writes a PNG and, for programs that know no better, a BMP on white;
it reads what `Bitmap::decode` reads. A platform without pictures leaves the two functions out.

Files that the user drags in from another program are events too (`files_over`, `files_leave`,
`files_drop`). The router looks for the control under them, or a root, that takes them, and tells it
until they leave or are dropped.

`include/finlet/inspect.hpp` looks into a running UI: the control at a point, and each of its style
values with the rule or the control that gives it. The Python widgets' inspector is made with it.

The backends:

- **An engine's own**: its 2D renderer and its input. Such an adapter lives in the engine, not here,
  and may use what the engine uses.
- **SDL3** (`backends/*_sdl3.cpp`): a Platform on SDL3's video and events and a
  Renderer on SDL3's 2D renderer (`SDL_Renderer`), for programs that use SDL. Optional
  (`FINLET_SDL3=ON`); SDL comes from the program or is fetched at a pinned release. Each window
  gets its own `SDL_Renderer` (or the program's), Finlet's textures are kept in memory and
  uploaded to each as it needs them, and SDL's software renderer, which cannot blend
  premultiplied triangles, gets straight alpha instead. Its tests draw on SDL's offscreen driver
  and read the pixels back, and also on the native renderer where there is a display.
  A window's scale is its display's, so the platform converts between logical pixels and SDL's
  window coordinates, which are framebuffer pixels on Windows and X11.
- **Finlet's own windowing library** (platform), for applications and anything else
  without an engine. See below.
- **Renderers on a graphics API**, attached to that library's windows. The first
  is **OpenGL 3.3 / OpenGL ES 3 / WebGL 2**: one renderer for every desktop and the
  browser (GL is deprecated on macOS but still works). Direct3D 11 and Vulkan are
  there too; others (Metal, WebGPU) follow where a program needs them.
- Others (a browser canvas, a program's own) as programs need them. Every backend is replaceable:
  a program may use Finlet's windowing library with its own renderer, or its own platform with
  one of Finlet's renderers.

### Finlet's windowing library

A small library of its own, in the manner of Rust's winit: windows and input, nothing more. It
is `backends/platform_*.cpp`, as its own CMake target, and the core does not depend on it.

- **Does:** create and destroy windows (with popups and parents where the system allows), the
  event loop (blocking, polling, and woken from another thread), pointer, touch, pen, keyboard
  with physical keys and the layout's characters, input methods, the clipboard, cursor shapes,
  display scale and work areas, opening links. It fills `Platform` and turns the system's events
  into Finlet's `Event`s, and it can be used by a program without Finlet's core.
- **Does not:** draw. Each window hands out its native handles (`HWND`, `NSView`, an X11 window,
  a Wayland surface, a canvas), and a renderer makes its own surface on them.
- **Systems, in order:** Windows (Win32), then Linux (Wayland and X11), macOS (Cocoa), and the
  browser. Each is written on the system's own API (rule 2: no code copied from winit or SDL).

**Windows (done).** `make_window_system()` (`window.hpp`) gives a `WindowSystem`: a `Platform`
with `open` for the main window, `poll`, `wait` and `wake` for the program's own loop, sizes,
scales, file dialogs and the native handles a renderer needs. On Win32 it has:

- any number of windows, each at its own screen's scale (per-monitor DPI, version 2), and popups
  that never take the focus from the window they belong to;
- mouse, touch and pen through the pointer messages. A pen's points between two messages all come,
  each with its own time, pressure and position finer than a pixel, so a stroke keeps its shape;
- input methods through IMM32: the text field draws what is composed, the event tells the part
  being converted, and the candidates open under the caret. A password field has none;
- a frame callback (`set_frame`), since Windows runs a loop of its own while a window is dragged or
  resized.

**The browser (done).** `backends/platform_web.cpp`, by Emscripten: window 0 is the page's `#canvas`.

- The browser has the loop. `App.run` in Python gives it over with `WindowSystem::run`, which calls
  the program's step before each time the screen is drawn; `wait` returns at once there, and says
  whether there is anything to do. The program's code is the same as on a desktop, and nothing has
  to be suspended (no Asyncify or JSPI).
- Text and input methods come through a hidden text area under the caret. Pasting takes what the
  browser gives with the keys; otherwise it asks the user.
- There are no font files, so a `GlyphSource` draws with the page's `system-ui` font on a canvas of
  its own.
- No other windows: menus, dialogs, docks and `InnerWindow`s are inside. File dialogs that wait are
  impossible; `browse` and `download` stand for them.

**Linux: X11 or Wayland.** `make_window_system` takes X11 where a server answers, which Wayland's
desktops have too (XWayland), else Wayland, and gives null where neither is. The environment variable
`FINLET_WINDOWS=wayland` or `FINLET_WINDOWS=x11` takes that one or none. What the two share (keys, file
dialogs, links, fonts, the loop) is `backends/platform_linux.cpp`.

**X11 (done).** Nothing of X11 is needed to build: `backends/xlib.hpp` declares what is used, and the
libraries are loaded when a program runs. It has:

- the mouse, touch and pens through XInput 2, with a pen's pressure and positions finer than a pixel,
  and a touchpad's smooth scrolling;
- physical keys by the kernel's codes, which Linux's X servers use. Text and input methods go through
  XIM (ibus and fcitx answer it), and the text field draws what is composed. For XIM the program's
  `LC_CTYPE` becomes the user's, when it is still "C";
- the desktop's scale (`Xft.dpi`, one for all screens), its cursors, and work areas a screen;
- the clipboard, also of long texts and pictures that come in parts. As X has it, they go with the
  program;
- files dropped on a window (XDND);
- file dialogs by `zenity` or `kdialog`, whichever the desktop has, and links by `xdg-open`;
- fonts as fontconfig chooses them.

X tells a window's size and place later than it was asked: a program goes by the events. Weston, which
shows WSL's windows, never tells where a utility window is, so a tool window is an ordinary one there.

X11's tests play the user and the other programs from a second connection. Their windows open outside the
screens; `FINLET_TEST_ON_SCREEN=1` adds the ones that show.

**Wayland (done).** Nothing of it is needed to build either: `backends/wayland.hpp` has the messages of the
protocols, and libwayland and libxkbcommon are loaded when a program runs. Only `wl_compositor` and
`xdg_wm_base` have to be there; without another protocol what it is for is missing or done otherwise.

- Nobody is told where a window is, so `position_windows` is false: `set_window_rect` changes a window's
  size only, and docks and the inspector stay inside their window. `focus_window` asks (xdg-activation),
  and the compositor decides.
- Popups go by their parent. The compositor moves one that would leave the screen, or makes it smaller, and
  `map_point` tells where it is. `work_area` is as far as the screen could reach from the window.
- Where the compositor draws no title bars (GNOME, Weston) Finlet does: a title bar with its buttons, and
  borders to take hold of, on surfaces around the window's. `window_size` is without them.
- Scales with a fraction (fractional-scale and viewporter), else whole ones.
- The mouse, the wheel in parts of a notch, touch, and pens with their pressure (tablet-v2; a tablet's own
  buttons and rings are not used). The held key repeats here, as the compositor wants it.
- Input methods through text-input-v3; without it only accents and the compose key.
- The clipboard (texts and pictures, which go with the program) and files dropped on a window.
- Cursors by their names (cursor-shape), else from the desktop's theme.
- When the compositor goes away, the main window is told to close.

Its tests bring a small compositor of their own, which speaks the protocol over a socket, so they need no
desktop. To run the others on a real one: `FINLET_WINDOWS=wayland FINLET_TEST_ON_SCREEN=1`.

On Windows the tests send messages to windows on a desktop of their own; `FINLET_TEST_ON_SCREEN=1` puts them
on the user's, the only place where input methods, OpenGL and Vulkan work. The renderers' tests
open theirs there, outside the screens and without the keyboard; a renderer that does not start is
not tested, or a failure with `FINLET_NEED_RENDERERS=1` (set it where there is a graphics card).

### Finlet's renderers

`backends/renderer_*.cpp` draw a `Frame` on the windows of that library: **OpenGL 3.3** (by WGL, GLX or EGL), **Direct3D 11** on Windows, and **Vulkan 1.0**. `make_renderer` takes
one by name or the first that works. All three:

- draw every window of a frame, each into an image of 4 samples a pixel, and show them; of several
  windows only the last waits for the screen;
- can give back what a window shows (`capture`), which the tests compare;
- say when the graphics card was lost (`lost`), and the App makes a new one. OpenGL does where the
  driver can tell (its context is made to be lost on a reset);
- on Wayland wait for the screen themselves (`wayland::Pace`), a tenth of a second at most: the drivers
  would wait as long as a window is hidden;
- load their API when they start, so a program runs where one is missing. Vulkan's shaders are
  committed compiled (`backends/shaders/compile.py`).

In a browser the OpenGL renderer runs on WebGL 2: the same code, with other words at the start of
its shaders and without `glPolygonMode`. When the browser gives a lost context back, the App makes a
new renderer as elsewhere.

Metal, and windows on macOS, come later.

### Draw data

- **Vertices**: position in logical pixels, uv, and colour (sRGB, premultiplied alpha, RGBA8);
  20 bytes, checked by `static_assert`. Programs and themes write colours with straight alpha
  (`Color`), and Finlet premultiplies them.
- **Indices**: 32 bits.
- **Commands**: each names a clip rectangle and a texture, and covers a contiguous run of
  indices.

The backend does three things:

- sets the scissor to the clip times `DrawData::scale`, rounding outwards and clamping to the
  framebuffer;
- binds the texture, or opaque white for none;
- blends premultiplied alpha (`ONE, ONE_MINUS_SRC_ALPHA`) in sRGB-encoded space. Premultiplied
  blending keeps alpha right when a UI is drawn into a render target, such as an offscreen panel
  or a texture that is composited later.

Shapes are triangulated by Finlet, so a backend needs no shape code. With a feather
(`DrawList::set_feather`, which `Ui` sets to one pixel of the screen) round and slanted edges
fade out over that width; without one they are hard, and a backend that wants them smooth uses
MSAA. The painter puts boxes and their borders on whole pixels of the screen, so that straight
sides stay sharp at any display scale.

Commands are cut only where the clip or the texture changes. One window is usually a handful of
draw calls: one per scroll area or popup, and one per image.

### Textures

A `TextureId` is one of three kinds. The kind is a field of its own, so no program handle can be
mistaken for one of Finlet's, tagged pointers included:

- **none** (0): untextured;
- **Finlet's own**: the font atlas and decoded images. Finlet creates, updates and destroys them
  with `TextureRequest`s at the head of the `Frame`. These are shared by every window and applied
  before any window is drawn. The pixels are premultiplied and stay valid until the next frame
  is built;
- **the program's**: something the program made with its backend, for example a game's render
  target shown in a viewport control (expected premultiplied). Finlet passes it through
  untouched.

So a backend needs one table, from Finlet's ids to its own textures, and no callbacks.

### Windows

Each window gets its own `DrawData` in the frame. A platform declares what it can do in
`PlatformCapabilities`:

- `windows`: real windows beside the main one. A platform without them (a game in full screen, a
  browser canvas) gets menus and tooltips drawn inside the window they belong to. So a
  game has its popups inside the window, and a tool has real windows.
- `popup_windows`: menus and tooltips as windows placed relative to their parent (Wayland
  allows this).
- `position_windows`: top-level windows placed on the screen (Wayland does not allow this).

A window's rectangle is relative to its parent when it has one, so popups work everywhere.
`work_area` keeps popups on the screen. `map_point` turns a point of one window into another's, which
a drag from window to window needs, and `WindowDesc::tool` makes a window that stays above its parent.

### Coordinates and scale

Everything is in logical pixels, with y pointing down. `DrawData::scale` and the
`window_resize` event carry the display's scale, so layout does not change with DPI.

## The core: controls and layout

`include/finlet/control.hpp`. A `Tree` owns its `Control`s. A control is a rectangle with a place
in the tree, what the program asked of its layout, and the rectangle the layout gave it. The core
knows no widget:

- **Kinds of layout**, not widget types: `place` (anchors, or where it was put), `panel` (the
  same, as big as its anchored children need), `flex`, `grid`, `center`, `scroll`, and `custom`,
  whose `ControlDelegate` arranges the children (split panes, tabs, docks, recycled list rows).
- **`ControlDelegate`** is all the core asks of a widget: its content's size (with height for
  width), its own arrangement, and word of its destruction. One delegate may serve every control
  of a binding; `Control::user` says which widget it is.
- **Names**: a `Control *` is valid until the control is destroyed; bindings keep a `ControlId`
  (an index and a generation), which is never taken for a later control in the same slot.
- **Bad values**: with no exceptions, a setter returns false and stores nothing. A binding turns
  that into its language's error.
- **Position**: what was asked (`position`, `size`) is kept apart from what the layout computed
  (`rect`); serialisation writes the former. `move_to` moves a control at once.

A layout runs for a root only when something in it changed, or the canvas did and its size
follows the canvas. Each control is measured once a pass. While a pass measures, the tree's
structure cannot change; a `custom` container may add, remove and change controls inside itself
while it arranges, and the same pass still lays them out.

`padding`, `margin`, `gap` and a scroll's gutter are style values: a control's own, or a
theme's.

### Pointing

`Control` has what drawing and hitting need and the layout does not see: `scale` about `pivot`,
`clips`, `z` (below 0: behind the parent), `takes_pointer`, `disabled` and `modal`.
`Control::transform` maps its space to its window, and `Tree::hit_test` finds the topmost control
at a point. A delegate's `has_point` may give a control another shape; an engine's adapter
may use it to keep pointers from controls of a paused scene.

`include/finlet/router.hpp`. A `Router` takes the platform's `Event`s for the windows of one tree,
and gives controls `ControlEvent`s through `ControlDelegate::event`:

- **Roots**: the program says which root is shown in which window. They are ordered by `z`, then
  as added. A visible modal root takes all the input of its own window; other windows go on.
- **Pointers**: the mouse, each finger and a pen hover and press on their own. A finger's pointer
  ends when it lifts.
- **Presses**: the control pressed holds the button until its release, wherever the pointer goes.
  `capture` moves the hold to another control, and the one that lost it gets `cancel`. So does one
  that was hidden or disabled, or whose window lost the focus.
- **Phases**: `down`, `up`, `click`, `drag` and `wheel` go down in capture, to the target, and up
  in bubble; true stops them. `enter`, `exit` and `cancel` go to their control alone.
- **What the UI took**: `handle` says whether an event was the UI's, so that a game leaves it
  alone. The release of a press the UI took is the UI's too, unless the press was cancelled whole
  (the window lost the focus, or the system took the pointer).
- **Handlers** may destroy controls, roots and windows: the router keeps ids, not pointers.

### Gestures, drag and drop, scrolling

The `Router` also makes these events; `Gestures` holds their distances and times:

- **Who takes a drag**: `drag_start` comes once a held pointer is 5 pixels from its press (10 for
  a finger), in phases. The control that handles it owns the drag. An ancestor that does becomes
  the holder, and the old one gets `cancel`.
- **Clicks**: the events of a press carry `clicks`: quick presses of one button, near each other,
  on one control.
- **Long press**: `long_press` for a finger that rests half a second. `update` takes the time for
  it, and `next_update` says when it falls due, for a program that sleeps between events.
- **Drag and drop**: `start_drag` in a `drag_start` or `long_press`, by the control or one around
  it. The payload is a number whose meaning is the program's. Then `drag_enter`, `drag_over` (true
  accepts), `drag_leave`, `drop` and `drag_end`. `drags` lists what is carried, to draw it. Escape
  ends one, and so does `cancel_drag`.

`include/finlet/scroll.hpp`: `ScrollDelegate` moves `LayoutKind::scroll` controls by the wheel, by
drags (the innermost scroll that can still move that way takes one) and by position bars, whose
places it also gives to whoever draws them, and by PageUp, PageDown, Home and End.

- Each pointer carries its own drag.
- Once `start_drag` ran, no `drag_start` follows, so a scroll around the source cannot take a drag
  that began with a long press.
- A drop target is asked again when controls move under a resting pointer.
- `drag_leave` comes only to controls that got `drag_enter`, also when a handler ends the drag.
- Two taps of a finger may be 20 pixels apart and still count as a double click.
- A bar keeps its drag when a scroll around it could move and it cannot.
- A wheel's sideways delta scrolls sideways.

### Focus and keys

`Control` has `focusable` and `neighbor` (where an arrow key goes from it). The `Router` keeps one
focused control for each window and gives it that window's keys and text:

- **The focus** comes by a press, Tab, the arrow keys or `focus`, and each `focus` event has its
  `blur`. A control that is hidden, disabled or outside a modal root loses it. A scroll around the
  control brings it into view.
- **A key** goes to a running drag (Escape), then to the focused control in phases (`key`), then to
  the shortcuts, then moves the focus or makes a `confirm` (Enter, Space) or `dismiss` (Escape).
- **What the UI took**: the repeats and the release of a key belong to whoever got its press.
- **Text**: `text` and `composition` go to the focused control in phases. Starting and stopping the
  platform's text input is the text field's.
- **Gamepads** have no events in `Event`: a program calls `move_focus`, `focus_next`, `confirm` and
  `dismiss`.

`include/finlet/shortcut.hpp`: `Shortcuts`, looked up from the focused control outwards. A shortcut
names a character of the user's layout (with the US key as the fallback where the key types no
ASCII) or a key by its place.

- Each window has its own focus, which stays when the window loses the keyboard; no `blur` comes.
- A press on a control that is not focusable focuses the nearest one around it that is.
- `focus` refuses a control outside the modal root at once, not at the next frame.
- Tab, the arrows, Enter, Space and Escape with Ctrl, Alt or Super held do nothing by themselves.
- The UI may use the repeats of a key whose press the program got, but the program still gets its
  release.
- Escape's event is `dismiss`; `cancel` is a pointer's.
- A shortcut's delegate may refuse it, which passes the key on. A disabled scope's do not run.

### Styles

`include/finlet/style.hpp`. A control takes each style value from its own (`Control::set_style`), then
from the nearest `Theme` with a matching rule, then, for the text values, from its parent. Selectors
are `[Type][.class]...[:state]...[::part]`, and the more
specific rule wins, then the later one.

- **Names** are numbers from a table, `Styles`, that trees and their themes share. A binding declares
  its widgets' types, values, parts and states there. There are at most 64 states.
- **Values** are a number, a `Vec2`, `Edges`, a `Color`, a `NineSlice`, a `FontRef` or nothing. Each
  has a `StyleKind`, which checks it when a theme is made or an own value set.
- **`ThemeBuilder`** makes a `Theme`, which never changes. `rules` and `variables` give it back, for
  a binding to save.
- **States**: the `Router` keeps `hover`, `held`, `focus` and `focus_visible` on the controls, up to
  date before a handler hears of the event; the widget sets its own.
- **Kept lookups**: a control keeps what the themes gave it with the states that answer depends on. An
  own value is not kept, so animating one leaves every other lookup alone.
- **Popups**: `set_style_parent` gives a root the styles of the control it was opened for.

- A failed lookup is a `StyleStatus`, not an exception. The layout then goes on without the value.
- A state change with a rule for a value that a layout reads (`Button:hover` with a `padding`) lays
  out again. Colours, backgrounds, `radius` and `border_width` never do.
- Two spellings of one selector (`Button.a.b`, `Button.b.a`) are one rule.
- Any declared value can be a control's own.
- `bar_width` and `bar_gap` are the core's; the other widget values are still their widget's.

The default theme, theme files and drawing (a control's box, its focus ring, a nine-slice) come with
the widgets.

## Text

`include/finlet/text.hpp`. `Fonts` holds a program's fonts and the glyphs drawn so far, in alpha
textures of its own that go to the renderer as `TextureRequest`s.

- **Reading fonts**: `stb_truetype` (`third_party/stb`, unmodified), behind `Fonts`: no header of
  Finlet names it. It draws outlines only, so colour emoji do not show.
- **Setting text**: a glyph for a code point, with no kerning or shaping, and advances of whole
  logical pixels. A character the font lacks comes from the fallback fonts, then
  from a `GlyphSource` of the program (a browser's canvas), which also draws everything while there
  is no font.
- **Lines** break at spaces, beside CJK characters with the usual rules for punctuation,
  and inside a word only when it is too wide alone. `TextLimits` also shortens with an ellipsis.
- **Glyphs** are made for the framebuffer's pixels, so text is sharp at any display scale and any
  `Control::scale`. At a fractional scale they fall on quarter pixels.
- **The atlas** has pages of 1024 x 1024. Past eight, the one not used for the longest time is emptied;
  a page that the frame uses never is.

Positions are byte offsets of UTF-8; a binding whose strings count characters converts them. The text
an input method is composing is drawn by the text field.

## Drawing, the program and the bindings

**Painting** (`paint.hpp`). `paint` draws a tree with a `Painter`: a control's `draw`, its children,
then `draw_over`. The painter moves, zooms, fades and clips, draws shapes, text and pictures, and a
style's background and border for a control or a part of one. `theme.hpp` declares the widgets' types,
parts and states, has the themes that come with Finlet (three looks, `ThemeLook`: tide, slate and coral, each dark and light), and reads themes from JSON.

**Bitmaps** (`bitmap.hpp`). Pixels that a program changes, for painting programs: a brush that dabs
along a line with a thickness at each end, blending, flood fill, PNG out, and PNG, JPEG, BMP and GIF
in (stb). Only the part that changed since the last frame is sent to the renderer.

**Ui and App** (`ui.hpp`, `app.hpp`). A `Ui` is a tree, its router, fonts, textures and styles over a
`Platform`: `handle` takes an event and `frame` gives what to draw, for any number of windows. An
engine has one and gives it both. An `App` is a program of its own: the windowing library, a renderer
and a `Ui`. It draws only when something happened or asked for a frame.

**The C API** (`capi/finlet.h`). One flat header over one `Ui`, for every other language: controls
are numbers, a control's callbacks get the number its owner chose, and a wrong number does nothing.
Snakehead (`snakehead.ffi`) and CPython (cffi) both read the header's declarations
(`python/finlet_build.py`, kept the same by `tools/check_capi.py`), so there is one binding to keep.
An engine that embeds Finlet links the static library `finlet_c_embed` and hands its `Ui` over with
`use_for_c` (`capi/embed.hpp`). The same widgets then work in it, with `EngineApp` for `App`. When
the scripts end, what they put into the Ui goes with them.

**The widgets** (`python/finlet`; guide: `python.md`) are typed Python over it, one source for both.
Two rules came from that:

- No control hands `self` out in its constructor. Snakehead would then check, at each read of a field
  of a class made from it, that the field is set.
- What a control may call back is known by its number while it is in a tree; one that was never put
  anywhere is only its owner's.

**A UI as JSON** (`python/finlet/form.py`) is what a layout tool saves; people write Python. So the
file has no language of its own, and what a control does is not in it: the program gives that by the
control's name. A control is written by comparing it with a new one of its type, and only what differs
is in the file. The numbers and colours given to one control over the themes are kept in Python for
this (`OwnStyle`). A type that needs the program (a table's rows) leaves its place, and is an error
to read until the program registers it. A picture is the program's ID, a URI or base64.

Finlet is a C++ library and Python its binding, so C++ reads and writes the same files (`form.hpp`), for the widgets that C++ has.

**Widgets in C++** (`widget.hpp`, `widgets.hpp`). A `Widget` is its control's delegate, is made by `make`
or `add`, and ends with its control. The program's functions are called in the middle of a widget's
own, and may destroy it, so its memory stays with the `Ui` until none of them can be running
(`Ui::retire`). Without RTTI, `as<Button>()` compares the address of a variable that each class has.

`describe` names a widget's fields once, for reading and for writing. What is as in a new widget is left
out of the file, by comparing with one.

A widget may do something later: `Ui::after` calls a function in a frame to come. Menus and tooltips
ask the `Ui` for windows of their own, which come from the `App`, or from an engine's `Platform`.

The widgets move to C++ in steps. There are the boxes, text, buttons, choices, sliders and pictures
(`widgets.hpp`), text of several looks (`rich.hpp`), fields (`fields.hpp`), menus, dropdowns, dialogs and tooltips (`popups.hpp`), a combo
box (`choices.hpp`), splits, tabs and inner windows (`panes.hpp`), and lists and trees (`lists.hpp`).
Docks, tables, plots, dates, colours, the canvas and actions are still only Python's.
`samples/form.cpp` draws a file as the Python widgets do. Python has its own of each until all are
there, and then calls these.

`python -m finlet.reload` runs a program again when it is saved. It is for CPython alone, and no other
module imports it, so that Snakehead does not see it. It ends the program's controls, but not the
window, and leaves `App.run` by an exception, so a program needs no change for it.

A widget's constructor in Python takes what is its own, and `options(...)` the rest: Snakehead has no
`**kwargs`. What the user does calls the functions given to a widget (`on_press`). The immediate-mode calls are methods of an
`Immediate`, which any control may hold, in any window.

**Popups.** A menu or tooltip that fits into its window is drawn there. One that would stick out gets
a popup window (`FIN_WINDOW_POPUP`), where the platform has them, placed in the screen's work area.
The modal root stays in the parent, which keeps the keyboard, and passes the keys on. Such a menu
closes when the user turns to another window or program (`FIN_APP_LEFT`), and moves with its parent.

**Dock panels in windows.** A floating stack of a `DockSpace` that is let go of outside the window
moves into a tool window. While the pointer drags one there, its window holds the pointer, so the stack
stays where it is until the drop; the space and the other stacks show where it would go. A window is
placed by the corner of the space's window, in the saved layout too, and moved back in reach when the
screens are others than when it was saved. The close button docks a panel that cannot be closed.

**Text of several looks** (`rich.hpp`). A `RichText` is a list of `TextSpan`s; its markup is only a short way
to write them, and is no Markdown: it has no blocks. The spans are measured one by one, and lines break
across them as in one text. Bold, italic and code are the system's fonts, asked for when first used; the
characters that such a font does not have come from the usual one, and bold ones are then drawn twice, a
little apart. A program or an engine names its own fonts by `Ui::set_font_loader`.

**Motion** (`motion.hpp`). `Ui::animate` runs before the layout of each frame, by the frame's time, and starts
with the first frame after the call, so a program that slept does not jump. Colours between two states need no
animation of their own: a control remembers the states it had and when they changed, and `Control::value_now`
mixes the two values while `transition` lasts. So a control at rest costs nothing, and themes need no change.
Only what a box is drawn with, not sizes: those would lay out the window again in each frame.

**Gradients and shadows.** Both are style values, `background` and `shadow`, so themes, files and a control's
own style have them. A gradient is the shape itself, cut where one of its 2 to 4 colours is, with colours at the
points (`DrawList::shade`); a shadow is rings around a rounded rectangle that fade as a Gaussian blur does
(`DrawList::shadow`). So the renderers know nothing of either, and all is still drawn in one go. A shadow does
not make its control bigger, and is cut off with the control's parent where that clips. `transition` mixes them,
too, as it does the other values of a box: `radius` and `border_width`.

**Rows of different heights** (`lists.hpp`). With `wrap` a list asks each row for its height when it is laid
out, and keeps where the rows end, so that a place is found by halves and the bar is exact from the start. It
asks again when the width or the font changes: for 10,000 rows of text that takes some milliseconds each time
the window is made wider. Heights guessed until a row is seen would spare it, but let the bar jump.
`refresh(first)` keeps the rows before, which makes a growing log cheap.

**Curves** (`curve.hpp`). Bezier curves and smooth lines through points become points no further from
the curve than a fifth of a pixel. `Painter`, `Bitmap::stroke_curve` and Python's smooth `Stroke` use
them; the last goes from middle to middle of the pen's points, with the points as the curves' handles.

## What is not there yet

- **macOS**: Cocoa windows and a Metal renderer.
- **Text shaping**: right to left, ligatures.
- **Widgets that only Python has**: docks, tables, plots, dates, colours, the canvas and actions.
- **Android and iOS**:
   - There already: touch, gestures, scrolling that goes on by itself, scaling, the place of the caret for an input
     method, and shaders for OpenGL ES 3, which Android has.
   - To add for each: a `Platform` (one window that fills the screen, that the system may take away and give
     back with its graphics), and on iOS the Metal renderer that macOS wants too.
   - To add for both: the part of a window that no notch or bar covers, the on-screen keyboard (shown for a
     field, with its kind, and the field kept in view above it), handles and a menu for marking text by
     touch, sizes for fingers in the themes, and the button or gesture that goes back.
   - So until then: nothing may work by hover or the right button alone, no second window may be needed,
     and a renderer has to be able to lose its device and get all textures anew.

## Python's widgets are the ones in C++

Python's widgets stand for C++'s, a group at a time: the labels, buttons,
check boxes, sliders, progress bars, pictures, fields, lists, menus, dialogs and panes. What only Python has (docks, tables, plots, dates,
colours, the canvas) stays there until C++ needs it.

- A widget is made by its name (`fin_widget_new("Button")`), and its fields are read and set by theirs: those
  of its `describe`, which a file has too (`field` and `set_field` in form.hpp). So a new widget needs no
  functions of its own in the C API, unless it does more than have fields.
- What the user does comes back through one callback (`fin_widget_callback`).
- A Python class made from a widget may override its drawing, size and events: the program is called for
  those, and `fin_own_draw`, `fin_own_measure` and `fin_own_event` are the widget's own part, `super()` in
  Python. For the plain classes nothing is called: 600 of them take half as long to draw as before.

## Controls are Finlet's own tree

Controls are never an engine's nodes or objects. They form Finlet's own tree, with its own properties, as
Unreal's widgets (UMG/Slate) are separate from its actors. An engine shows such a tree through a host:

- there may be any number of hosts, anywhere among the engine's objects;
- a host shows its tree over the screen, or in the world, following what it hangs from (a health bar
  under an enemy);
- the engine's adapter exposes a control's properties to the engine's own animation and editor, and
  stores a host's tree through Finlet's JSON;
- objects of the engine inside a UI are drawn by a control that shows a texture of the program.
