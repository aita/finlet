# Programs in Python

`python/finlet` is one package of typed Python. Snakehead compiles it with your program, and CPython
runs it as it is; both call the C API (`capi/finlet.h`). To build and run, see the
[README](../README.md); `python/samples` has programs that show most of what is here.

```python
import finlet as ui
```

## The program

- `App(title, width, height, renderer="automatic")` opens the main window. It comes before any
  control, and there is one at a time. `renderer` may also be `opengl`, `direct3d11` or `vulkan`.
  `app.run()` runs until the main window is closed or `app.quit()` is called. A program with a loop
  of its own calls `app.step(wait)` until it gives False, then `app.end()`.
- `app.root` is what the window shows. Give a control in it `anchor="full"` to fill the window.
- `app.open_window(title, width, height, x=, y=, parent=)` opens another `Window`, with its own
  `root`, focus and scale. With a parent it stays above it. `window.on_close` may keep it open
  (return True), `on_closed` hears that it is gone, `window.close()` closes it.
- `after(seconds, f)` and `every(seconds, f)` call something later; `.stop()` ends it.
  `before_frames(f)` calls it before each frame. Nothing is drawn while nothing happens: ask for
  the next frame with `animate()` while something moves.
- `Shortcut("ctrl+s", f)`; Ctrl is Command on a Mac. `scope=` limits it to when the focus is inside
  a control, `owner=` to a control's window. `MenuBar` makes those of its items.
- `open_file(done, title, filters)` asks for a file and calls `done(path)`; `open_files` for one or
  more, and calls `done(paths)`; `save_file(write, title, name, extension, filters)` asks where to save
  and calls `write(path)`. With `folder` they start there. `ask_open_file`, `ask_open_files`,
  `ask_save_file` and `ask_folder` wait for the answer and return it, but not in a browser.
- `copy_text`, `open_url`, `load_font`, `decode_font`, `message`, `toast`.
  Load only fonts that you trust: a font file is not checked against a harmful one.

On Linux a program uses X11 where it is, which Wayland's desktops have too. `FINLET_WINDOWS=wayland` in the
environment has it use Wayland itself. There no program can place its windows: `open_window` works, but
docks and the inspector stay inside.

In a browser (`tools/build_web.py`) a program has one window, the page's canvas:

- `app.run()` does not return, so nothing that the program needs may be after it.
- `open_window` cannot work, and `app.can_open_windows` is False. Menus, dialogs and docks are drawn
  inside; `InnerWindow` stands for a tool window.
- Files are copies: `open_file` lets the user choose one, and `save_file` downloads what was written.
  `ask_open_file`, `ask_save_file` and `ask_folder` return None: a page cannot see folders.
- Text is drawn with the page's own font, and there is no fixed-width one. `load_font` reads a file
  that was built in: `SNAKEHEAD_LINK_FLAGS="--embed-file=font.ttf@/font.ttf"` with `build_web.py`.

In a game or another program that an engine runs, `EngineApp()` stands for `App`: the engine has the
loop and opens the windows, and `app.window(number)` is the one it calls `number`. The rest is the
same.

### While you write it

```
python -m finlet.reload program.py
```

runs the program on CPython, and again each time that you save it, or a module of its folder that it
imports. The window stays open. `--also theme.json` (before the program) watches another file.

- The tab, scrolling, folds, dividers, docks and inner windows stay as the user left them. What the
  user did not touch is as the new code has it. The program's own values start anew.
- Code that Python cannot read is told in a line at the bottom, and the program goes on. An error
  while the program starts is shown in the window until the next save.
- Another size of the main window, or renderer, needs a new start, and so does a change of Finlet.
- `main` is left by an exception at each save, so what a `finally` does is done.

## Controls

A program is a tree of controls. `parent.add(a, b)` puts them in and returns the parent, so trees can
be written as they look. `control.options(...)` sets what several widgets share, and returns the
control:

| Options | |
|---|---|
| `x`, `y`, `width`, `height` | the place and the size in a window or a `Panel`; boxes and grids place what is in them themselves |
| `min_width`, `min_height`, `max_width`, `max_height` | limits |
| `anchor`, `set_offset` | what it fills of a `Panel`: `full`, `center`, `top_left`, `bottom_wide`, ... |
| `grow`, `shrink`, `basis`, `align_self`, `justify_self` | in a `Flex` or a `Grid` |
| `padding`, `margin` | room inside and outside |
| `visible`, `disabled`, `focusable`, `opacity`, `z_index` | |
| `tooltip`, `cursor`, `classes` | |

Containers: `Panel` (by anchors), `HBox`, `VBox`, `Flex`, `Grid`, `Center`, `Spacer`, `Scroll`,
`Split` (panes with lines to drag), `Tabs` with `TabPage`s, `DockSpace` with `DockPanel`s (below), `Dialog`.

Widgets: `Label`, `RichText` (below), `Button`, `Checkbox`, `Toggle`, `RadioButton` with a `RadioGroup`, `Slider`,
`RangeSlider`, `ProgressBar`, `Spinner`, `Separator` (with a title or without), `Dropdown`,
`ComboBox` (with a search field), `TextInput` (one line or several, passwords, input methods, undo),
`NumberField`, `SpinBox`, `DragNumber`, `VectorField`, `AngleField`, `DateField`, `Calendar`,
`ColorField`, `ColorPicker`, `ColorSwatch`, `ListView`, `TreeView`, `Table`, `Plot`, `Selectable`,
`Link`, `Bullet`, `ArrowButton`, `PictureButton`, `MenuButton`, `MenuBar`, `popup_menu`, `Picture`,
`Canvas`, `Drawing`. `Collapsing` folds what is in it, `InnerWindow` is a window that stays inside a control, in a frame like the system's,
and `ZoomView` zooms and moves one.

A text that wraps (`Label(..., wrap=True)`, `RichText`) takes the width it is given and asks for none of its own.
In a box that does not stretch it, give it a `min_width`.

`RichText` has parts that look different, and links. They are written with marks, or given one by one:

```python
ui.RichText("Some **bold**, *italic*, __underlined__, ~~old~~ and `code`, and [a link](more)", on_link=show)

text = ui.RichText()
text.set_spans([ui.Span("wrnog", underline="wavy", underline_color=0xFF0000FF), ui.Span(" word", bold=True)])
```

A backslash before a mark makes it a character. Without `on_link`, a link opens as a URL.

`Table` shows rows by a function for each column, and draws only what shows, so there may be very
many. The user sorts it by a title, drags the columns' edges and places, hides them by the right
button, and changes cells where a column has `on_edit`:

```python
files = ui.Table(
    [
        ui.Column("Name", lambda i: names[i], grow=1.0, on_edit=rename),
        ui.Column("Size", lambda i: f"{sizes[i]:.0f}", 80.0, align="right", key=lambda i: sizes[i]),
    ],
    len(names),
)
```

Of a `ListView` or `TreeView` only the rows in view are drawn, so there may be very many. With `wrap` each
row is as high as its text needs, and `follow` keeps the end in view while rows come there:

```python
log = ui.ListView(lines, wrap=True, follow=True)
lines.append("A line, which may be long")
log.refresh(len(lines) - 1)      # from that row on; without a number, all of them
```

A class made from `ListView` shows something else than text: it has `count` and `draw_row`, and with `wrap`
`height_of`, which is asked for once for each row and width.

`Plot` shows lines, points, bars and histograms: `plot.line(ys, name="speed")`. The wheel zooms it, a
drag moves it and a double click shows all again.

A widget tells the program through functions given to it: `on_press`, `on_change`, ... They hear
what the user does, not what the program sets. A widget whose value the user drags (`Slider`,
`ColorPicker`, a text field) also has `on_edit_begin` and `on_edit_end`: one undo step is what lies
between them.

**How long a control lives.** Until `destroy()`, which also ends the ones inside it, or until its
window closes. `remove()` only takes it out, to put it in again. A control that is never put anywhere
must be destroyed if the program makes many.

## Gradients and shadows

```python
card.set_gradient([0x5B8DEFFF, 0x7A4FE0FF])                      # from the top down
card.set_gradient([0xFF8A5CFF, 0xE0468BFF], end=(1.0, 1.0))      # to the bottom right corner
card.set_shadow(0x00000070, blur=20.0, y=8.0)
```

A theme or a file has them as values of `background` and `shadow`, on any widget and in any state; a theme
may also keep one in a variable:

```json
"Button.primary": {
    "background": {"gradient": ["#5b8def", "#7a4fe0"], "from": [0, 0], "to": [1, 0], "at": [0, 1]},
    "shadow": {"color": "#00000070", "offset": [0, 8], "blur": 20, "spread": 0}
}
```

A `draw` of one's own has `p.gradient` and `p.shadow`.

## Motion

The colours of a widget go from one state to another in a tenth of a second (`"transition"` in a theme,
in seconds). A program moves a control with `animate`:

```python
card.animate(opacity=1.0, shift=(0.0, 0.0), seconds=0.3)
card.animate(scale=1.1, ease="spring", on_done=next_card)
light.animate(opacity=0.3, seconds=0.8, times=0, back=True)     # to and fro, until another animate
```

`opacity`, `scale` and `shift` change how it is drawn and where the pointer finds it, not the layout;
`position`, `size` and `min_size` do. `ease` is `linear`, `in`, `out`, `in_out`, `overshoot`, `bounce` or
`spring`. For anything else `animate_with(step, seconds)` calls the program with the way from 0 to 1.

All of it ends with its control. Where the user asked the system for no animations (Windows and
browsers), everything is at its end at once; `set_motion` says so for the program.

## Actions and undo

An `Action` says once what the user can do. It goes into menus as it is, `button()` makes a button of
it, and its keys work through the `MenuBar` it is in, or through `listen()`:

```python
save = ui.Action("Save", doc.save, shortcut="ctrl+s", enabled_when=lambda: doc.history.modified)
grid = ui.Action("Grid", doc.switch_grid, checked_when=lambda: doc.grid)

bar.add_menu("File", [save, ui.separator(), grid])
tools.add(save.button(), grid.button(ui.PictureButton(grid_icon)))
```

All of them follow what the action says: greyed out, pushed in, the text. Without a `..._when`, set
`save.enabled`, `save.checked` or `save.text` yourself.

A `History` keeps what the user did as steps of two functions, one to take it back and one to do it
again:

```python
history = ui.History()
history.do("Rename", lambda: node.rename(new), lambda: node.rename(old))  # does it now
history.add("Stroke", put_old_pixels, put_new_pixels)  # was done already
bar.add_menu("Edit", [history.undo_action(), history.redo_action()])  # "Undo Stroke"
```

Steps in a row with the same `merge="size"` become one until `seal()`: add them in a slider's
`on_change`, and seal in its `on_edit_end`. What is added between `begin("Paste")` and `end()` is one
step too. `mark_saved()` and `modified` tell whether there is something to save. A text field has its
own undo, which goes first while it has the focus.

## A UI as JSON

A UI is written as one expression, a control in a control, and `to_json` gives it as a text:

```python
def form() -> ui.Control:
    return ui.VBox(gap=8.0).add(
        ui.Label("Name"),
        ui.TextInput(placeholder="Yours").options(name="name"),
        ui.Button("OK", classes="primary").options(name="ok"),
    )


text = ui.to_json(form())
```

```json
{
  "format": "finlet.ui",
  "version": 1,
  "root": {
    "type": "VBox",
    "gap": 8,
    "children": [
      { "type": "Label", "text": "Name" },
      { "type": "TextInput", "name": "name", "placeholder": "Yours" },
      { "type": "Button", "name": "ok", "text": "OK", "classes": "primary" }
    ]
  }
}
```

`from_json(text)` makes the controls again. What they do stays in the program, by their names:

```python
made = ui.from_json(text)
made.button("ok").on_press = lambda: save(made.text_input("name").text)
app.root.add(made.root)
```

- The file is for tools to write and read, and has no expressions, variables or conditions: those are
  Python's. Only what is not as usual is in it. It has the controls as they are then, also what the
  user entered, but no password.
- `made.control(name)` finds any control; `button`, `label`, `text_input`, `number`, `checkbox`,
  `slider`, `dropdown` and `list_view` know its class. `made.item("File/Open")` is a menu's item.
- A field that is wrong, or that there is none of, is a `ValueError` with its place:
  `root.children[1].text: a text is wanted`.
- A widget of the program's own needs `register("Card", make, save)`. `make(fields)` makes it from
  `fields.text("title")`, `.number`, `.flag`, `.color`, `.controls()`; `save(control, fields)` puts
  them there. Size, padding, anchor and the like are done for it.
- A `Table`, `Plot` or `Drawing` shows what the program has. Its type, name and place are written; to
  read it, the program registers how to make it.

The picture of a `Picture`, a `PictureButton` or a `Canvas`'s layer is in the file in one of three ways:

| `"image"` | written for | read by |
|---|---|---|
| `{"id": "hero"}` | a bitmap with a `resource`, the program's own name for it | `find_image(id)`, which gives the bitmap; without it the picture stays empty and keeps its ID |
| `{"uri": "images/hero.png"}` | one from `load_bitmap`, or with a `uri` | `read_uri(uri)`, which gives the file's bytes; without it, a path from `folder` |
| `{"base64": "iVBORw0K..."}` | any other, and all with `to_json(control, embed=True)` | Finlet |

```python
made = ui.from_json(text, find_image=pictures.get, read_uri=engine_read, folder="ui")
```

C++ reads and writes the same files (`finlet/form.hpp`), but only with the widgets that C++ has so far.

The same ID or URI is one bitmap. A bitmap that is painted on is no longer its file: its `uri` is
emptied. `made.bitmaps` are those that `from_json` made, to `free` with the controls.

## Files and pictures from other programs

`control.on_files` gets the paths of the files that the user drops on the control, or on anything in
it that does not take them itself; `app.root.on_files` those for the whole window. While they are over
it, the control has the state `files`, for a theme to show. In a browser the paths are of copies. A
widget may handle the events `files_over`, `files_leave` and `files_drop` (with `e.files`) in
`ui_event` instead.

`copy_text` and `copy_bitmap(bitmap)` put something on the clipboard. `paste_bitmap(done)` asks for a
picture: `done` gets a `Bitmap` a little later, or `None`. A browser may ask the user first, and lets a
program do either only right after a key or a click.

## Panels that the user arranges

```python
docks = ui.DockSpace(canvas).options(anchor="full")  # what is in the middle
layers = docks.dock(ui.DockPanel("Layers", layer_list), "right")
docks.dock(ui.DockPanel("Colors", ui.ColorPicker()), "right")  # below it
docks.tab(ui.DockPanel("Brushes", brushes, closable=True), layers)  # behind it, as a tab
docks.float_panel(ui.DockPanel("Navigator", navigator), 300.0, 80.0)
```

The user drags a tab to an edge, beside or into another stack, or anywhere to float; drags the lines
between them; folds a stack with its arrow; closes a panel with its cross (`docks.show(panel)` brings
it back). A panel that is let go of outside the window gets a window of its own, which stays above the
other; its tab, dragged over the space or another stack, brings it back. The program does the same with
`docks.detach(panel, x, y)`, and wants none of it with `docks.windows = False`. `docks.on_change` hears of each change; `save_layout()` gives the arrangement as text and
`load_layout(text)` applies one. Panels are known there by `key`, their title unless it is given.
`samples/docks.py` shows it all.

## A widget of your own

```python
class Meter(ui.Control):
    def __init__(self, value: float) -> None:
        super().__init__(type_name="Meter")
        self.value = value

    def content_size(self, width: float) -> tuple[float, float]:
        return 120.0, 16.0

    def draw(self, p: ui.Painter) -> None:
        p.rect(0.0, 0.0, self.width, self.height, 0x202020FF, 8.0)
        p.rect(0.0, 0.0, self.width * self.value, self.height, 0x4D9DE0FF, 8.0)

    def ui_event(self, e: ui.UIEvent) -> bool:
        if e.kind in ("down", "drag"):
            self.value = min(max(e.x / self.width, 0.0), 1.0)
            return True
        return False
```

Set the fields of its own before calling methods of `self` in the constructor.

A class may also extend a widget. What `super()` does is then the widget's own part, which may be in C++:

```python
class NewButton(ui.Button):
    def draw(self, p: ui.Painter) -> None:
        super().draw(p)
        p.circle(self.width - 8.0, 8.0, 3.0, ui.rgb(255, 60, 60))
```

The labels, buttons, check boxes, sliders, progress bars, pictures and fields are the widgets of C++. Such a widget
draws and answers the user without calling Python, but a class made from one is called for `draw`,
`content_size` and `ui_event`. A property that is given what it cannot have raises a `ValueError`.
What is made from a field may also override `changed` and `submitted`, which call `on_change` and
`on_submit`.

Events, by `e.kind`: `enter`, `exit`, `down`, `up`, `click`, `drag` (every move while the button is
held, wherever the pointer is), `cancel` (the press was taken away: no `up` comes), `wheel`,
`long_press`, `drag_start` (answer it with `start_drag(payload)`, or True to keep the drag), `drag_enter`, `drag_over`,
`drag_leave`, `drop`, `drag_end`, `focus`, `blur`, `key`, `key_up`, `text`, `composition`,
`confirm` (Enter or Space on what has the focus) and `dismiss` (Escape). An event goes to the control
under the pointer or with the focus, and on to the ones it is in until one returns True.

Colours are numbers, `0xRRGGBBAA`; `rgb(r, g, b)` and `color("#rrggbb")` make them.

## Themes

`set_theme(default_theme(light=True))`; `default_theme(look="slate")` is small and square, as on
desktop systems, and `look="coral"` round and roomy, after Material Design. Or a theme of JSON over
one of them:

```python
theme = ui.parse_theme(
    """{
    "format": "finlet.theme", "version": 1,
    "rules": {
        "Button": {"radius": 12, "background": "#335577"},
        "Button.danger:hover": {"background": "#cc3333"},
        "Meter": {"background": "#000000"}
    }
}""",
    ui.default_theme(),
)
ui.set_theme(theme)
```

A rule names a type (a widget's own, or `type_name`), classes (`options(classes="danger")`), states
(`hover`, `held`, `focus`, `disabled`, `checked`, `selected`, ...) and a part (`Slider::knob`). One
control takes a value of its own with `set_number("radius", 4.0)` and `set_color("background", c)`.

To see which rule wins, open the inspector: `ui.inspect()`, or
`ui.Shortcut("ctrl+shift+i", ui.toggle_inspector)`. Point at a control of the running program: it is
marked with its margin and its padding, and the inspector lists its size, its place and every style
value with the rule and the variable that gave it. It has a window of its own; its last button puts it
inside the program's window and out again, and `ui.inspect(separate=False)` opens it there, as it always
is in a browser. A press chooses the control, and the program goes on
as usual, so that `:hover` and `:held` show as they come. Escape ends picking. (While a dialog
of the program is open, it takes the input of its window, so an inspector inside has to wait.)

## Painting

`Bitmap(width, height)` is a picture that the program changes: `fill`, `flood`, `blend` (layers, and
pasting), `read` and `write` (an undo step keeps what `read` gave), `copy`, `save` (PNG), and
`load_bitmap(path)`, of at most 64 million pixels.
`decode_bitmap(file)` and `decode_font(file, family)` take the file's bytes, for a program that reads
its files itself: out of an archive, or with its engine's loader. Finlet keeps a copy. Free the big ones with `free()`.

`Stroke(bitmap, brush, x, y, pressure)` paints a line with `to(x, y, pressure)`. A `Brush` has a
colour, a size, `hardness`, `spacing`, `flow`, a blend mode (`erase` among them), and `thin`, the part
of its size that is left at no pressure. `stroke.changed` is the rectangle to keep for undo.
With `smooth=True` it rounds the corners between the points; call `end()` when the pen is lifted.

`Canvas(width, height)` shows layers of bitmaps, zooms with the wheel and moves with the middle
button or Space. `on_begin`, `on_move` and `on_end` get a `PenPoint`: the place in the picture's
pixels, the pressure (1.0 for a mouse), and the device. All the points that the system saw come, also
those between two frames, so a fast stroke stays round. `flatten()` makes one bitmap of the layers.

## Immediate mode

For tools, a function that says what there is, each frame:

```python
def tools(im: ui.Immediate) -> None:
    with im.panel("Brush", 10.0, 10.0):
        state.size = im.slider("Size", state.size, 1.0, 100.0)
        if im.button("Clear"):
            state.clear()


ui.Immediate(app.root, tools)
```

There is a call for nearly every widget: `drag`, `vector`, `range_slider`, `dropdown`, `combo`,
`color`, `date`, `list_box`, `table`, `plot`, `menu`, ... `with` puts widgets inside others: `panel`,
`window`, `row`, `column`, `grid`, `scroll`, `collapsing`, `tabs` with `tab`s, and `disabled`.
`tooltip` is for the widget before it.

## Tests

`TestApp(width, height)` is a program without windows: `click_on`, `pointer`, `key`, `type` and
`frame(seconds)` stand for the user and the time. `python/tests` is written with it.

## With Snakehead

A program's folder has a `snakehead.build` that says where the package and the library are; see
`python/samples/snakehead.build`. A callback is a function that returns nothing where the package says
`Callable[..., None]`: a `lambda` that returns a value is refused. Numbers with a point are `float`s:
write `10.0`, not `10`.
