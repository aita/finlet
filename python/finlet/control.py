"""Controls: the base of every widget, the containers, and the events they get.

A Control stands for one of Finlet's own (capi/finlet.h), by its number. The two live together:
a control is there from its making until `destroy`, which also destroys the ones inside it. One
that is taken out with `remove` stays, and may be put in again.
"""

import json
import math
from collections.abc import Callable
from typing import Annotated, Any, Final, Self

from _finlet import ffi, lib

from finlet.motion import Animation, forget_motions, start

# What Finlet calls a control for. The first three always; the others only for a control that
# says so (`calls`), as most do nothing there.
CALL_EVENT: Final = 1
CALL_MEASURE: Final = 2
CALL_WRAPS: Final = 4
CALL_ARRANGE: Final = 8
CALL_DRAW: Final = 16
CALL_DRAW_OVER: Final = 32
CALL_HAS_POINT: Final = 64
CALL_CAPTURE: Final = 128
CALL_USUAL: Final = 19

PLACE: Final = 0
PANEL: Final = 1
FLEX: Final = 2
GRID: Final = 3
CENTER: Final = 4
SCROLL: Final = 5
CUSTOM: Final = 6

KINDS: Final = (
    "enter",
    "exit",
    "down",
    "up",
    "click",
    "drag",
    "cancel",
    "wheel",
    "drag_start",
    "long_press",
    "drag_enter",
    "drag_over",
    "drag_leave",
    "drop",
    "drag_end",
    "focus",
    "blur",
    "key",
    "key_up",
    "confirm",
    "dismiss",
    "text",
    "composition",
    "files_over",
    "files_leave",
    "files_drop",
)
PHASES: Final = ("capture", "target", "bubble")
BUTTONS: Final = ("", "left", "right", "middle", "x1", "x2")
POINTERS: Final = ("mouse", "touch", "pen")
CURSORS: Final = (
    "arrow",
    "text",
    "pointer",
    "crosshair",
    "move",
    "not_allowed",
    "wait",
    "progress",
    "resize_ew",
    "resize_ns",
    "resize_nwse",
    "resize_nesw",
    "hidden",
)
ALIGNS: Final = ("stretch", "start", "center", "end")
ALIGN_SELVES: Final = ("auto", "stretch", "start", "center", "end")
JUSTIFIES: Final = ("start", "center", "end", "space_between", "space_around", "space_evenly")
ANCHORS: Final[dict[str, tuple[float, float, float, float]]] = {
    "full": (0.0, 0.0, 1.0, 1.0),
    "center": (0.5, 0.5, 0.5, 0.5),
    "top_left": (0.0, 0.0, 0.0, 0.0),
    "top": (0.5, 0.0, 0.5, 0.0),
    "top_right": (1.0, 0.0, 1.0, 0.0),
    "left": (0.0, 0.5, 0.0, 0.5),
    "right": (1.0, 0.5, 1.0, 0.5),
    "bottom_left": (0.0, 1.0, 0.0, 1.0),
    "bottom": (0.5, 1.0, 0.5, 1.0),
    "bottom_right": (1.0, 1.0, 1.0, 1.0),
    "top_wide": (0.0, 0.0, 1.0, 0.0),
    "bottom_wide": (0.0, 1.0, 1.0, 1.0),
    "left_tall": (0.0, 0.0, 0.0, 1.0),
    "right_tall": (1.0, 0.0, 1.0, 1.0),
}

SHIFT: Final = 1
CTRL: Final = 2
ALT: Final = 4
SUPER: Final = 8
PRIMARY: Final = 16

STATE_HOVER: Final = 1
STATE_HELD: Final = 2
STATE_FOCUS: Final = 4
STATE_FOCUS_VISIBLE: Final = 8
STATE_DISABLED: Final = 16


def rgb(r: int, g: int, b: int, a: int = 255) -> int:
    """A colour: 0xRRGGBBAA."""
    return (r & 255) << 24 | (g & 255) << 16 | (b & 255) << 8 | (a & 255)


def color(text: str) -> int:
    """A colour from "#rrggbb" or "#rrggbbaa"."""
    digits = text[1:] if text.startswith("#") else ""
    if len(digits) == 6:
        digits += "ff"
    if len(digits) != 8:
        raise ValueError(f"no colour: {text}")
    return int(digits, 16)


def name_index(names: tuple[str, ...], name: str, what: str) -> int:
    for i in range(len(names)):
        if names[i] == name:
            return i
    raise ValueError(f"{what}: {name!r} is none of {', '.join(list(names))}")


def style_name(name: str) -> int:
    """The number of a style value, a part, a type or a class. (Kept: they do not change.)"""
    known = _names.get(name)
    if known is not None:
        return known
    n: int = lib.fin_name(name.encode())
    _names[name] = n
    return n


_names: dict[str, int] = {}
_states: dict[str, int] = {}


def state_mask(name: str) -> int:
    """The bit of a state, declared when it is new."""
    known = _states.get(name)
    if known is not None:
        return known
    n: int = lib.fin_declare_state(name.encode())
    if n == 0:
        raise ValueError(f"no state can be named {name!r}")
    _states[name] = n
    return n


def forget_names() -> None:
    """The next program numbers its names anew."""
    _names.clear()
    _states.clear()
    _own.clear()


class UIEvent:
    """What happened to a control. See KINDS for `kind`, and docs/python.md for each."""

    def __init__(self, kind: str) -> None:
        self.kind = kind
        self.phase = "target"
        self.window = 0
        self.x = 0.0
        self.y = 0.0
        self.start_x = 0.0
        self.start_y = 0.0
        self.delta_x = 0.0
        self.delta_y = 0.0
        self.pointer = 0
        self.pointer_kind = "mouse"
        self.button = ""
        self.clicks = 0
        self.pressure = 0.0
        self.time = 0.0
        self.mods = 0
        self.key = ""
        self.character = ""
        self.repeat = False
        self.text = ""
        self.cursor = 0
        self.selection = 0
        self.files: list[str] = []
        """Of a "files_drop": their paths."""
        self.target: Control | None = None
        self.source: Control | None = None
        self.payload: Any = None
        self.accepted = False

    @property
    def shift(self) -> bool:
        return self.mods & SHIFT != 0

    @property
    def ctrl(self) -> bool:
        return self.mods & CTRL != 0

    @property
    def alt(self) -> bool:
        return self.mods & ALT != 0

    @property
    def primary(self) -> bool:
        """Ctrl, or Command on a Mac: of the usual shortcuts."""
        return self.mods & PRIMARY != 0


class TextLook:
    """How text is drawn: a font's number, a size and a colour."""

    def __init__(self, font: int, size: float, color: int) -> None:
        self.font = font
        self.size = size
        self.color = color

    def width(self, text: str) -> float:
        w: float = lib.fin_text_width(self.font, self.size, text.encode())
        return w

    def measure(self, text: str, wrap: float = 0.0) -> tuple[float, float]:
        s = lib.fin_text_size(self.font, self.size, text.encode(), wrap)
        w: float = s.x
        h: float = s.y
        return w, h

    @property
    def line_height(self) -> float:
        """What a line of a widget takes, the same for them all."""
        return float(math.ceil(self.size * 1.25))

    @property
    def baseline(self) -> float:
        b: float = lib.fin_font_baseline(self.font, self.size)
        return b


class Painter:
    """Draws, inside Control.draw, in the control's space: (0, 0) is its top-left corner."""

    def rect(
        self, x: float, y: float, width: float, height: float, color: int, radius: float = 0.0
    ) -> None:
        lib.fin_draw_rect(x, y, width, height, radius, color)

    def gradient(
        self,
        x: float,
        y: float,
        width: float,
        height: float,
        colors: list[int],
        radius: float = 0.0,
        start: tuple[float, float] = (0.0, 0.0),
        end: tuple[float, float] = (0.0, 1.0),
    ) -> None:
        """A rectangle in 2 to 4 colours, from one point of it to another: (0, 0) is its top left
        corner, (1, 1) its bottom right."""
        c = ffi.new("unsigned int[]", colors)
        lib.fin_draw_gradient(
            x,
            y,
            width,
            height,
            radius,
            c,
            ffi.NULL,
            len(colors),
            start[0],
            start[1],
            end[0],
            end[1],
        )

    def shadow(
        self,
        x: float,
        y: float,
        width: float,
        height: float,
        color: int,
        blur: float,
        radius: float = 0.0,
    ) -> None:
        """What a rectangle keeps from the light, `blur` wide at its edges: to draw before it."""
        lib.fin_draw_shadow(x, y, width, height, radius, blur, color)

    def outline(
        self,
        x: float,
        y: float,
        width: float,
        height: float,
        line: float,
        color: int,
        radius: float = 0.0,
    ) -> None:
        lib.fin_draw_frame(x, y, width, height, radius, line, color)

    def line(self, x0: float, y0: float, x1: float, y1: float, line: float, color: int) -> None:
        lib.fin_draw_line(x0, y0, x1, y1, line, color)

    def lines(
        self, points: list[tuple[float, float]], line: float, color: int, closed: bool = False
    ) -> None:
        lib.fin_draw_lines(_flat(points), len(points), line, color, 1 if closed else 0)

    def smooth(
        self, points: list[tuple[float, float]], line: float, color: int, closed: bool = False
    ) -> None:
        """A smooth line through all the points."""
        lib.fin_draw_smooth(_flat(points), len(points), line, color, 1 if closed else 0)

    def curve(
        self,
        start: tuple[float, float],
        leave: tuple[float, float],
        come: tuple[float, float],
        end: tuple[float, float],
        line: float,
        color: int,
    ) -> None:
        """A Bezier curve: from `start` towards `leave`, to `end` from `come`."""
        lib.fin_draw_curve(
            start[0], start[1], leave[0], leave[1], come[0], come[1], end[0], end[1], line, color
        )

    def shape(self, points: list[tuple[float, float]], color: int) -> None:
        """A filled shape without dents."""
        lib.fin_draw_shape(_flat(points), len(points), color)

    def circle(self, x: float, y: float, radius: float, color: int) -> None:
        lib.fin_draw_rect(x - radius, y - radius, 2.0 * radius, 2.0 * radius, radius, color)

    def ring(self, x: float, y: float, radius: float, line: float, color: int) -> None:
        lib.fin_draw_frame(x - radius, y - radius, 2.0 * radius, 2.0 * radius, radius, line, color)

    def text(self, text: str, x: float, baseline: float, look: TextLook) -> float:
        """One line; returns the x after it."""
        end: float = lib.fin_draw_text(look.font, look.size, text.encode(), x, baseline, look.color)
        return end

    def text_box(
        self,
        text: str,
        x: float,
        y: float,
        width: float,
        height: float,
        look: TextLook,
        align: str = "left",
        valign: str = "center",
        wrap: bool = False,
        overflow: str = "visible",
    ) -> None:
        flags = 1 if wrap else 0
        if overflow == "clip":
            flags |= 2
        elif overflow == "ellipsis":
            flags |= 4
        ax = 1 if align == "center" else 2 if align == "right" else 0
        ay = 1 if valign == "center" else 2 if valign == "bottom" else 0
        lib.fin_draw_text_box(
            look.font, look.size, text.encode(), x, y, width, height, look.color, ax, ay, flags
        )

    def bitmap(
        self, bitmap: int, x: float, y: float, width: float, height: float, tint: int = 0xFFFFFFFF
    ) -> None:
        lib.fin_draw_bitmap(bitmap, x, y, width, height, tint)

    def box(
        self,
        control: "Control",
        part: str,
        x: float,
        y: float,
        width: float,
        height: float,
        states: int = -1,
    ) -> None:
        """The style's background and border for a part of the control ("": its own)."""
        lib.fin_draw_box(control.id, x, y, width, height, style_name(part) if part else 0, states)

    def focus_ring(
        self, control: "Control", x: float, y: float, width: float, height: float
    ) -> None:
        lib.fin_draw_focus_ring(control.id, x, y, width, height)

    def clip(self, x: float, y: float, width: float, height: float) -> None:
        """Until `unclip`: only what is inside shows."""
        lib.fin_draw_clip(x, y, width, height)

    def unclip(self) -> None:
        lib.fin_draw_unclip()

    def save(self) -> None:
        """Until `restore`: move, zoom and fade."""
        lib.fin_draw_save()

    def restore(self) -> None:
        lib.fin_draw_restore()

    def move(self, x: float, y: float) -> None:
        lib.fin_draw_move(x, y)

    def zoom(self, scale: float) -> None:
        lib.fin_draw_zoom(scale)

    def fade(self, opacity: float) -> None:
        lib.fin_draw_fade(opacity)


def _flat(points: list[tuple[float, float]]) -> Annotated[ffi.CData, "float[]"]:
    out = ffi.new("float[]", max(1, 2 * len(points)))
    for i in range(len(points)):
        out[2 * i] = points[i][0]
        out[2 * i + 1] = points[i][1]
    return out


painter: Final = Painter()


def setup(
    control: int, what: int, a: float, b: float = 0.0, c: float = 0.0, d: float = 0.0
) -> None:
    """Sets something of a control, by its number.

    The constructors of the widgets use this and the next three instead of methods: so none hands
    `self` out before the constructor of a class made from it has set its own fields, which
    Snakehead would have to check at every read of them.
    """
    lib.fin_set(control, what, a, b, c, d)


def give_type(control: int, name: str) -> None:
    """The type that a theme's rules know it by; declared when it is new."""
    if lib.fin_set_type(control, style_name(name)) == 0:
        lib.fin_declare_type(name.encode(), 0)
        if lib.fin_set_type(control, style_name(name)) == 0:
            raise ValueError(f"no type can be named {name!r}")


class OwnStyle:
    """What was given to one control, over the themes: Finlet has the values, this what to save."""

    def __init__(self) -> None:
        self.classes = ""
        self.sides: dict[str, tuple[float, float, float, float]] = {}
        self.numbers: dict[str, float] = {}
        self.colors: dict[str, int] = {}
        self.others: dict[str, str] = {}  # gradients, shadows and nothing, as JSON


_own: dict[int, OwnStyle] = {}


def own_style(control: int) -> OwnStyle:
    known = _own.get(control)
    if known is not None:
        return known
    s = OwnStyle()
    _own[control] = s
    return s


def give_classes(control: int, names: str) -> None:
    if lib.fin_set_classes(control, names.encode()) == 0:
        raise ValueError(f"no classes: {names!r}")
    own_style(control).classes = names


def give_number(control: int, name: str, value: float) -> None:
    if lib.fin_style_set_number(control, style_name(name), value) == 0:
        raise ValueError(f"{name} cannot be {value}")
    own_style(control).numbers[name] = value


def give_sides(
    control: int, name: str, left: float, top: float, right: float, bottom: float
) -> None:
    if lib.fin_style_set_sides(control, style_name(name), left, top, right, bottom) == 0:
        raise ValueError(f"a {name} is not negative")
    own_style(control).sides[name] = (left, top, right, bottom)


def give_json(control: int, name: str, value: str) -> None:
    if lib.fin_style_set_json(control, style_name(name), value.encode()) == 0:
        raise ValueError(ffi.string(lib.fin_error()).decode())
    own = own_style(control)
    own.others[name] = value
    own.colors.pop(name, None)


def color_text(color: int) -> str:
    """A colour as JSON and themes have it, "#rrggbbaa"."""
    return f"#{color & 0xFFFFFFFF:08x}"


def give_state(control: int, name: str, on: bool) -> None:
    lib.fin_set_state(control, state_mask(name), 1 if on else 0)


def no_calls(control: int) -> None:
    """Of a widget in C++ whose class has nothing in Python: it does all itself. (A class made from it
    is called, for what it may override.)"""
    lib.fin_widget_calls(control, 0)


def put_number(control: int, field: str, value: float) -> None:
    """Sets a number or a flag of a widget in C++, by the field's name in a file; `put_text` a text
    or a choice. One that is gone takes nothing."""
    if lib.fin_widget_set(control, field.encode(), value) == 0:
        _refused(control)


def put_text(control: int, field: str, value: str) -> None:
    if lib.fin_widget_set_text(control, field.encode(), value.encode()) == 0:
        _refused(control)


def _refused(control: int) -> None:
    if lib.fin_control_exists(control) != 0:
        raise ValueError(ffi.string(lib.fin_error()).decode())


def get_number(control: int, field: str) -> float:
    v: float = lib.fin_widget_get(control, field.encode())
    return v


def get_flag(control: int, field: str) -> bool:
    return get_number(control, field) != 0.0


def get_text(control: int, field: str) -> str:
    text: str = ffi.string(lib.fin_widget_text(control, field.encode())).decode()
    return text


def adopt(control: int, children: "list[Control]", child: "Control") -> None:
    """Puts a first child in."""
    lib.fin_control_add(control, child.id, -1)
    children.append(child)
    controls[child.id] = child


class Control:
    """A rectangle in the tree of controls. Override `draw`, `content_size` and `ui_event`.

    `x`, `y`, `width` and `height` are what is asked for; a container and an anchor decide in
    the end, and `rect` tells what came of it.

    With a `kind` it is a widget in C++, by its name in a file ("Button"), and `calls` says what of
    it comes here: a class with an override needs that. What `draw`, `content_size` and `ui_event`
    are here is the widget's own, so an override can call `super()`.
    """

    def __init__(
        self,
        x: float = 0.0,
        y: float = 0.0,
        width: float = 0.0,
        height: float = 0.0,
        *,
        type_name: str = "",
        layout: int = 0,
        calls: int = 19,
        kind: str = "",
        given: int = 0,  # a control of a widget in C++, instead of a new one
    ) -> None:
        self.id = 0
        self.children: list[Control] = []
        self.payload: Any = None  # of a drag it started
        self._tooltip = ""
        self._part = given != 0
        self.told_late = False  # it may be told something just after it was destroyed
        self.name = ""  # the program's own
        self.on_files: Callable[[list[str]], None] | None = None
        """Files that the user drops on it or on what is inside, from outside the program. While
        they are over it, it has the state "files" for a theme."""
        made: int = given
        if made == 0:
            made = (
                lib.fin_widget_new(kind.encode(), calls, 0)
                if kind
                else lib.fin_control_new(layout, calls, 0)
            )
        if made == 0:
            raise RuntimeError("make the App before its controls")
        self.id = made
        if x != 0.0 or y != 0.0:
            lib.fin_set(made, lib.FIN_POSITION, x, y, 0.0, 0.0)
        if width != 0.0 or height != 0.0:
            lib.fin_set(made, lib.FIN_SIZE, width, height, 0.0, 0.0)
        if type_name:
            give_type(made, type_name)

    # ---- for a widget to override ----

    def content_size(self, width: float) -> tuple[float, float]:
        """The room its content needs, inside the padding; at that width, or its narrowest
        when `width` is below 0 (only a control that has CALL_WRAPS is asked with one)."""
        s = lib.fin_own_measure(self.id, width)
        w: float = s.x
        h: float = s.y
        return w, h

    def draw(self, p: Painter) -> None:
        """Draws it, before the controls inside it. By default its style's box."""
        lib.fin_own_draw(self.id)

    def draw_over(self, p: Painter) -> None:
        """Draws over the controls inside it (CALL_DRAW_OVER)."""

    def ui_event(self, e: UIEvent) -> bool:
        """An event for it or for one inside it. True: it is dealt with."""
        done: int = lib.fin_own_event(self.id)
        return done != 0

    def ui_event_capture(self, e: UIEvent) -> bool:
        """The same, before the one inside it sees it (CALL_CAPTURE)."""
        done: int = lib.fin_own_event(self.id)
        return done != 0

    @property
    def tooltip(self) -> str:
        """What shows when the mouse rests on it, or on something inside it that has none."""
        return self._tooltip

    @tooltip.setter
    def tooltip(self, text: str) -> None:
        if text != self._tooltip:
            self._tooltip = text
            lib.fin_set_tooltip(self.id, text.encode())

    def take_part(self, part: "Control") -> None:
        """Keeps a control that the widget in C++ has inside it."""
        self.children.append(part)
        controls[part.id] = part

    def act(self, what: str, value: float) -> bool:
        """Has a widget in C++ do as the user would: "press", "toggle", "choose"."""
        controls[self.id] = self
        done: int = lib.fin_widget_do(self.id, what.encode(), value)
        return done != 0

    def told(self, what: int, a: float, b: float, text: str) -> None:
        """A widget in C++ says what the user did with it (a FIN_TOLD_)."""

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        """Places the controls inside it, with `place_at` (CUSTOM and CALL_ARRANGE)."""

    def has_point(self, x: float, y: float) -> bool:
        """Whether the pointer there is on it (CALL_HAS_POINT)."""
        return 0.0 <= x < self.width and 0.0 <= y < self.height

    def on_destroyed(self) -> None:
        """It is gone."""

    # ---- the tree ----

    @property
    def alive(self) -> bool:
        """Until it is destroyed."""
        on: int = lib.fin_control_exists(self.id)
        return on != 0

    @property
    def parent(self) -> "Control | None":
        """What it is in."""
        return controls.get(lib.fin_control_parent(self.id))

    def add_child(self, child: "Control", index: int = -1) -> None:
        """Puts a control inside it, last or before the one at `index`."""
        before = child.parent
        if lib.fin_control_add(self.id, child.id, index) == 0:
            raise ValueError("this control cannot be put there")
        if before is not None:
            before.children.remove(child)
        controls[self.id] = self
        controls[child.id] = child
        if index < 0 or index >= len(self.children):
            self.children.append(child)
        else:
            self.children.insert(index, child)

    def add(self, *children: "Control") -> Self:
        """Puts controls inside it, and returns itself: VBox().add(a, b)."""
        for c in children:
            self.add_child(c)
        return self

    def remove(self) -> None:
        """Takes it out of its parent, or its window."""
        parent = self.parent
        if parent is not None and lib.fin_control_detach(self.id) == 0:
            raise RuntimeError("a control cannot be taken out while its tree is measured or drawn")
        lib.fin_root_remove(self.id)
        if parent is not None:
            parent.children.remove(self)

    def destroy(self) -> None:
        """Ends it and the ones inside it."""
        if not self.alive:
            return
        parent = self.parent
        controls[self.id] = self
        if lib.fin_control_destroy(self.id) == 0:
            if self.alive:
                raise RuntimeError(
                    "a control cannot be destroyed while its tree is measured or drawn"
                )
            return  # (it is being destroyed)
        if parent is not None and self in parent.children:
            parent.children.remove(self)

    def show_in(self, window: int) -> None:
        """Makes it a root of a window, by the window's number: over what is there already."""
        controls[self.id] = self
        lib.fin_root_add(self.id, window)

    def clear(self) -> None:
        """Destroys the ones inside it."""
        for c in list(self.children):
            c.destroy()

    def inside(self, other: "Control") -> bool:
        """Whether it is the other, or in it."""
        c: Control | None = self
        while c is not None:
            if c is other:
                return True
            c = c.parent
        return False

    @property
    def window(self) -> int:
        """The window it is shown in; -1: none."""
        w: int = lib.fin_window_of(self.id)
        return w

    # ---- what is asked of the layout ----

    def _set(self, what: int, a: float, b: float = 0.0, c: float = 0.0, d: float = 0.0) -> None:
        if lib.fin_set(self.id, what, a, b, c, d) == 0:
            raise ValueError(
                "a value that a control cannot have" if self.alive else "the control is gone"
            )

    def _one(self, what: int) -> float:
        a: float = lib.fin_get(self.id, what).a
        return a

    def _two(self, what: int) -> tuple[float, float]:
        v = lib.fin_get(self.id, what)
        a: float = v.a
        b: float = v.b
        return a, b

    def _four(self, what: int) -> tuple[float, float, float, float]:
        v = lib.fin_get(self.id, what)
        a: float = v.a
        b: float = v.b
        c: float = v.c
        d: float = v.d
        return a, b, c, d

    def options(
        self,
        *,
        name: str | None = None,
        x: float | None = None,
        y: float | None = None,
        width: float | None = None,
        height: float | None = None,
        min_width: float | None = None,
        min_height: float | None = None,
        max_width: float | None = None,
        max_height: float | None = None,
        grow: float | None = None,
        shrink: float | None = None,
        basis: float | None = None,
        align_self: str | None = None,
        justify_self: str | None = None,
        anchor: str | None = None,
        padding: float | None = None,
        margin: float | None = None,
        classes: str | None = None,
        tooltip: str | None = None,
        cursor: str | None = None,
        visible: bool | None = None,
        disabled: bool | None = None,
        focusable: bool | None = None,
        opacity: float | None = None,
        z_index: int | None = None,
    ) -> Self:
        """Sets several at once, and returns itself: Button("OK").options(grow=1.0)."""
        if name is not None:
            self.name = name
        if x is not None or y is not None:
            px, py = self._two(lib.FIN_POSITION)
            self._set(lib.FIN_POSITION, px if x is None else x, py if y is None else y)
        if width is not None or height is not None:
            w, h = self._two(lib.FIN_SIZE)
            self._set(lib.FIN_SIZE, w if width is None else width, h if height is None else height)
        if min_width is not None or min_height is not None:
            w, h = self._two(lib.FIN_MIN_SIZE)
            self._set(
                lib.FIN_MIN_SIZE,
                w if min_width is None else min_width,
                h if min_height is None else min_height,
            )
        if max_width is not None or max_height is not None:
            w, h = self._two(lib.FIN_MAX_SIZE)
            self._set(
                lib.FIN_MAX_SIZE,
                w if max_width is None else max_width,
                h if max_height is None else max_height,
            )
        if grow is not None:
            self._set(lib.FIN_GROW, grow)
        if shrink is not None:
            self._set(lib.FIN_SHRINK, shrink)
        if basis is not None:
            self._set(lib.FIN_BASIS, basis)
        if align_self is not None:
            self._set(lib.FIN_ALIGN_SELF, float(name_index(ALIGN_SELVES, align_self, "align_self")))
        if justify_self is not None:
            self._set(
                lib.FIN_JUSTIFY_SELF, float(name_index(ALIGN_SELVES, justify_self, "justify_self"))
            )
        if anchor is not None:
            self.set_anchor(anchor)
        if padding is not None:
            self.set_padding(padding, padding, padding, padding)
        if margin is not None:
            self.set_margin(margin, margin, margin, margin)
        if classes is not None:
            self.set_classes(classes)
        if tooltip is not None:
            self.tooltip = tooltip
        if cursor is not None:
            self.set_cursor(cursor)
        if visible is not None:
            self.visible = visible
        if disabled is not None:
            self.disabled = disabled
        if focusable is not None:
            self.focusable = focusable
        if opacity is not None:
            self.opacity = opacity
        if z_index is not None:
            self.z_index = z_index
        return self

    def set_anchor(self, name: str) -> None:
        """What it fills of the control it is in: a name of ANCHORS, or "" for none."""
        if not name:
            self._set(lib.FIN_ANCHOR, -1.0)
            return
        a = ANCHORS.get(name)
        if a is None:
            raise ValueError(f"no anchor is named {name!r}")
        self._set(lib.FIN_ANCHOR, a[0], a[1], a[2], a[3])

    def set_anchor_box(self, left: float, top: float, right: float, bottom: float) -> None:
        self._set(lib.FIN_ANCHOR, left, top, right, bottom)

    def set_offset(self, left: float, top: float, right: float, bottom: float) -> None:
        """How far each side is inside its anchor."""
        self._set(lib.FIN_OFFSET, left, top, right, bottom)

    def set_padding(self, left: float, top: float, right: float, bottom: float) -> None:
        give_sides(self.id, "padding", left, top, right, bottom)

    def set_margin(self, left: float, top: float, right: float, bottom: float) -> None:
        give_sides(self.id, "margin", left, top, right, bottom)

    def move_to(self, x: float, y: float) -> None:
        """Moves it at once, without a layout."""
        self._set(lib.FIN_PLACE, x, y)

    def resize(self, width: float, height: float) -> None:
        """The size asked for."""
        self._set(lib.FIN_SIZE, width, height)

    @property
    def rect(self) -> tuple[float, float, float, float]:
        """x, y, width and height in its parent, as of the last layout."""
        return self._four(lib.FIN_RECT)

    @property
    def content_rect(self) -> tuple[float, float, float, float]:
        """The part inside its padding, in its own space."""
        return self._four(lib.FIN_CONTENT_RECT)

    @property
    def window_rect(self) -> tuple[float, float, float, float]:
        return self._four(lib.FIN_WINDOW_RECT)

    @property
    def x(self) -> float:
        return self._one(lib.FIN_RECT)

    @property
    def y(self) -> float:
        b: float = lib.fin_get(self.id, lib.FIN_RECT).b
        return b

    @property
    def width(self) -> float:
        c: float = lib.fin_get(self.id, lib.FIN_RECT).c
        return c

    @property
    def height(self) -> float:
        d: float = lib.fin_get(self.id, lib.FIN_RECT).d
        return d

    @property
    def min_size(self) -> tuple[float, float]:
        """The least the layout gives it."""
        return self._two(lib.FIN_NEEDED_SIZE)

    def mark_layout(self) -> None:
        """Its content changed size."""
        lib.fin_mark_layout(self.id)

    def place_at(self, x: float, y: float, width: float, height: float) -> None:
        """Its place, from its parent's `arrange`."""
        lib.fin_place(self.id, x, y, width, height)

    def to_window(self, x: float, y: float) -> tuple[float, float]:
        v = lib.fin_to_window(self.id, x, y)
        a: float = v.x
        b: float = v.y
        return a, b

    def from_window(self, x: float, y: float) -> tuple[float, float]:
        v = lib.fin_from_window(self.id, x, y)
        a: float = v.x
        b: float = v.y
        return a, b

    @property
    def visible(self) -> bool:
        return self._one(lib.FIN_VISIBLE) != 0.0

    @visible.setter
    def visible(self, on: bool) -> None:
        self._set(lib.FIN_VISIBLE, 1.0 if on else 0.0)

    @property
    def shown(self) -> bool:
        """Whether it and all it is in are visible, in a window."""
        return self._one(lib.FIN_SHOWN) != 0.0

    @property
    def opacity(self) -> float:
        return self._one(lib.FIN_OPACITY)

    @opacity.setter
    def opacity(self, v: float) -> None:
        self._set(lib.FIN_OPACITY, v)

    @property
    def scale(self) -> float:
        return self._one(lib.FIN_SCALE)

    @scale.setter
    def scale(self, v: float) -> None:
        self._set(lib.FIN_SCALE, v)

    @property
    def shift(self) -> tuple[float, float]:
        """How far from its place it is drawn, with what is inside it: for motion."""
        return self._two(lib.FIN_SHIFT)

    @shift.setter
    def shift(self, v: tuple[float, float]) -> None:
        self._set(lib.FIN_SHIFT, v[0], v[1])

    def animate(
        self,
        *,
        opacity: float | None = None,
        scale: float | None = None,
        shift: tuple[float, float] | None = None,
        position: tuple[float, float] | None = None,
        size: tuple[float, float] | None = None,
        min_size: tuple[float, float] | None = None,
        seconds: float = 0.2,
        ease: str = "out",
        delay: float = 0.0,
        times: int = 1,
        back: bool = False,
        on_done: Callable[[], None] | None = None,
    ) -> None:
        """Moves it there from where it is, in place of what moved the same of it before.

        `ease` is linear, in, out, in_out, overshoot, bounce or spring. `times` 0 goes on until
        another one for the same; with `back`, every second time goes backwards.
        """
        goals: list[tuple[int, float, float]] = []
        if opacity is not None:
            goals.append((lib.FIN_OPACITY, opacity, 0.0))
        if scale is not None:
            goals.append((lib.FIN_SCALE, scale, 0.0))
        for what, to in (
            (lib.FIN_SHIFT, shift),
            (lib.FIN_POSITION, position),
            (lib.FIN_SIZE, size),
            (lib.FIN_MIN_SIZE, min_size),
        ):
            if to is not None:
                goals.append((what, to[0], to[1]))
        if len(goals) == 0:
            raise ValueError("nothing is said that moves")
        for i in range(len(goals)):
            what, a, b = goals[i]
            done = on_done if i == len(goals) - 1 else None
            start(Animation(self.id, what, None, done), a, b, seconds, ease, delay, times, back)

    def animate_with(
        self,
        step: Callable[[float], None],
        seconds: float = 0.2,
        ease: str = "out",
        *,
        delay: float = 0.0,
        times: int = 1,
        back: bool = False,
        on_done: Callable[[], None] | None = None,
    ) -> Animation:
        """Calls `step` with the way from 0 to 1 before each frame, as long as the control is there."""
        a = Animation(self.id, -1, step, on_done)
        return start(a, 0.0, 0.0, seconds, ease, delay, times, back)

    @property
    def z_index(self) -> int:
        return int(self._one(lib.FIN_Z))

    @z_index.setter
    def z_index(self, v: int) -> None:
        self._set(lib.FIN_Z, float(v))

    # ---- input ----

    @property
    def disabled(self) -> bool:
        return self._one(lib.FIN_DISABLED) != 0.0

    @disabled.setter
    def disabled(self, on: bool) -> None:
        self._set(lib.FIN_DISABLED, 1.0 if on else 0.0)

    @property
    def focusable(self) -> bool:
        return self._one(lib.FIN_FOCUSABLE) != 0.0

    @focusable.setter
    def focusable(self, on: bool) -> None:
        self._set(lib.FIN_FOCUSABLE, 1.0 if on else 0.0)

    @property
    def modal(self) -> bool:
        return self._one(lib.FIN_MODAL) != 0.0

    @modal.setter
    def modal(self, on: bool) -> None:
        self._set(lib.FIN_MODAL, 1.0 if on else 0.0)

    @property
    def takes_mouse(self) -> bool:
        """Off: the pointer goes through it to what is behind."""
        return self._one(lib.FIN_TAKES_POINTER) != 0.0

    @takes_mouse.setter
    def takes_mouse(self, on: bool) -> None:
        self._set(lib.FIN_TAKES_POINTER, 1.0 if on else 0.0)

    @property
    def clips(self) -> bool:
        """Whether what is inside it shows only within its rectangle."""
        return self._one(lib.FIN_CLIPS) != 0.0

    @clips.setter
    def clips(self, on: bool) -> None:
        self._set(lib.FIN_CLIPS, 1.0 if on else 0.0)

    def set_cursor(self, name: str) -> None:
        """The pointer's shape over it: a name of CURSORS, or "" for none of its own."""
        self._set(lib.FIN_CURSOR, float(name_index(CURSORS, name, "cursor")) if name else -1.0)

    @property
    def focused(self) -> bool:
        return self.states & STATE_FOCUS != 0

    @property
    def hovered(self) -> bool:
        return self.states & STATE_HOVER != 0

    @property
    def held(self) -> bool:
        return self.states & STATE_HELD != 0

    def grab_focus(self) -> bool:
        ok: int = lib.fin_focus(self.id)
        return ok != 0

    def release_focus(self) -> None:
        if self.focused:
            lib.fin_clear_focus(self.window)

    def capture_pointer(self, pointer: int = 0) -> bool:
        """Takes the button that is held over another control."""
        ok: int = lib.fin_capture(self.id, pointer)
        return ok != 0

    def release_pointer(self, pointer: int = 0) -> None:
        lib.fin_release(self.id, pointer)

    def start_drag(self, payload: Any, pointer: int = 0) -> bool:
        """Starts a drag and drop, in its "drag_start" or "long_press"."""
        if lib.fin_start_drag(self.id, 0, pointer) == 0:
            return False
        self.payload = payload
        return True

    # ---- styles ----

    def set_type(self, name: str, base: str = "") -> None:
        """The type that a theme's rules know it by."""
        if base:
            lib.fin_declare_type(name.encode(), style_name(base))
        give_type(self.id, name)

    def set_classes(self, names: str) -> None:
        """Its classes, with spaces between: "primary wide"."""
        give_classes(self.id, names)

    @property
    def states(self) -> int:
        s: int = lib.fin_states(self.id)
        return s

    def set_state(self, name: str, on: bool) -> None:
        give_state(self.id, name, on)

    def style_number(
        self, name: str, fallback: float = 0.0, part: str = "", states: int = -1
    ) -> float:
        v: float = lib.fin_style_number(
            self.id, style_name(name), style_name(part) if part else 0, states, fallback
        )
        return v

    def style_color(self, name: str, fallback: int = 0, part: str = "", states: int = -1) -> int:
        v: int = lib.fin_style_color(
            self.id, style_name(name), style_name(part) if part else 0, states, fallback
        )
        return v

    def text_look(self, part: str = "", states: int = -1) -> TextLook:
        """The font, size and colour of its text."""
        t = lib.fin_style_text(self.id, style_name(part) if part else 0, states)
        font: int = t.font
        size: float = t.size
        c: int = t.color
        return TextLook(font, size, c)

    def set_number(self, name: str, value: float) -> Self:
        """A style value of its own, over the themes' ("radius", "gap", "text_size", ...)."""
        give_number(self.id, name, value)
        return self

    def set_color(self, name: str, value: int) -> Self:
        """The same for a colour ("background", "text_color", "border_color")."""
        if lib.fin_style_set_color(self.id, style_name(name), value) == 0:
            raise ValueError(f"{name} is no colour")
        own = own_style(self.id)
        own.colors[name] = value
        own.others.pop(name, None)
        return self

    def set_gradient(
        self,
        colors: list[int],
        start: tuple[float, float] = (0.0, 0.0),
        end: tuple[float, float] = (0.0, 1.0),
        at: list[float] | None = None,
    ) -> Self:
        """A background of 2 to 4 colours, from one point of it to another: (0, 0) is the top left
        corner, (1, 1) the bottom right. `at`: where on the way each is, 0 to 1."""
        names: list[Any] = [color_text(c) for c in colors]
        begin: list[Any] = [start[0], start[1]]
        to: list[Any] = [end[0], end[1]]
        value: dict[str, Any] = {"gradient": names, "from": begin, "to": to}
        if at is not None:
            places: list[Any] = [a for a in at]  # noqa: C416
            value["at"] = places
        give_json(self.id, "background", json.dumps(value))
        return self

    def set_shadow(
        self, color: int, blur: float = 8.0, x: float = 0.0, y: float = 2.0, spread: float = 0.0
    ) -> Self:
        """A shadow under it, moved by x and y; `spread`: how much bigger than the control. With
        a colour of 0 it has none."""
        if color == 0:
            give_json(self.id, "shadow", "null")
        else:
            offset: list[Any] = [x, y]
            value: dict[str, Any] = {
                "color": color_text(color),
                "offset": offset,
                "blur": blur,
                "spread": spread,
            }
            give_json(self.id, "shadow", json.dumps(value))
        return self

    def clear_style(self, name: str) -> None:
        """Gives a value back to the themes."""
        lib.fin_style_clear(self.id, style_name(name))
        own = own_style(self.id)
        own.sides.pop(name, None)
        own.numbers.pop(name, None)
        own.colors.pop(name, None)
        own.others.pop(name, None)

    def set_theme(self, theme: int) -> None:
        """A theme for it and all inside it; 0: none."""
        if lib.fin_set_theme(self.id, theme) == 0:
            raise ValueError("no such theme")


controls: dict[int, Control] = {}
"""The ones that Finlet may call: put into another or a window, and not destroyed."""
gone: dict[int, Control] = {}
"""Those with `told_late` that were destroyed since the last frame."""


# ---- the containers ----


class Panel(Control):
    """A box for other controls. They sit by their anchors, and it is as big as those need: one
    without an anchor stays where it is put, and does not count."""

    def __init__(
        self, x: float = 0.0, y: float = 0.0, width: float = 0.0, height: float = 0.0
    ) -> None:
        super().__init__(x, y, width, height, type_name="Panel", layout=PANEL)


class Root(Control):
    """What a window shows, over all of it, without a look of its own."""

    def __init__(
        self, x: float = 0.0, y: float = 0.0, width: float = 0.0, height: float = 0.0
    ) -> None:
        super().__init__(x, y, width, height, layout=PANEL)
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_ANCHOR, 0.0, 0.0, 1.0, 1.0)

    def set_design_size(self, width: float, height: float) -> None:
        """Lays it out for this size and scales it to the window; 0, 0: no more."""
        self._set(lib.FIN_DESIGN_SIZE, width, height)


class Flex(Control):
    """A row or a column. Children with `grow` share the free room."""

    def __init__(
        self,
        direction: str = "row",
        *,
        gap: float | None = None,
        align: str = "stretch",
        justify: str = "start",
        wrap: bool = False,
        kind: str = "",  # of a widget in C++, or a part of one: that has these already
        given: int = 0,
    ) -> None:
        own = not kind and given == 0
        super().__init__(type_name="Flex" if own else "", layout=FLEX, kind=kind, given=given)
        if not own:
            return
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_DIRECTION, 1.0 if direction == "column" else 0.0)
        setup(self.id, lib.FIN_ALIGN, float(name_index(ALIGNS, align, "align")))
        setup(self.id, lib.FIN_JUSTIFY, float(name_index(JUSTIFIES, justify, "justify")))
        setup(self.id, lib.FIN_WRAP, 1.0 if wrap else 0.0)
        if gap is not None:
            give_number(self.id, "gap", gap)


class HBox(Flex):
    def __init__(
        self,
        *,
        gap: float | None = None,
        align: str = "stretch",
        justify: str = "start",
        wrap: bool = False,
        kind: str = "",
        given: int = 0,
    ) -> None:
        super().__init__(
            "row", gap=gap, align=align, justify=justify, wrap=wrap, kind=kind, given=given
        )


class VBox(Flex):
    def __init__(
        self,
        *,
        gap: float | None = None,
        align: str = "stretch",
        justify: str = "start",
        wrap: bool = False,
        kind: str = "",
        given: int = 0,
    ) -> None:
        super().__init__(
            "column", gap=gap, align=align, justify=justify, wrap=wrap, kind=kind, given=given
        )


class Grid(Control):
    """Cells, filled left to right and top to bottom."""

    def __init__(self, columns: int = 2, *, gap: float | None = None) -> None:
        super().__init__(type_name="Grid", layout=GRID)
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_COLUMNS, float(columns))
        if gap is not None:
            give_number(self.id, "gap", gap)


class Center(Control):
    """Its children in its middle, at their own size."""

    def __init__(self) -> None:
        super().__init__(layout=CENTER)
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)


class Spacer(Control):
    """Empty room that grows, in a Flex."""

    def __init__(self, grow: float = 1.0) -> None:
        super().__init__()
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_GROW, grow)


class Scroll(Control):
    """A view of a control that may be bigger. The wheel, its bars, a drag and the keys move it."""

    def __init__(
        self,
        content: Control | None = None,
        *,
        horizontal: bool = False,
        vertical: bool = True,
        kind: str = "",
    ) -> None:
        super().__init__(type_name="" if kind else "Scroll", layout=SCROLL, kind=kind)
        setup(self.id, lib.FIN_SCROLL_AXES, 1.0 if horizontal else 0.0, 1.0 if vertical else 0.0)
        if content is not None:
            adopt(self.id, self.children, content)

    @property
    def scroll(self) -> tuple[float, float]:
        """How far the content is moved left and up."""
        return self._two(lib.FIN_SCROLL)

    @property
    def max_scroll(self) -> tuple[float, float]:
        return self._two(lib.FIN_MAX_SCROLL)

    @property
    def view_size(self) -> tuple[float, float]:
        return self._two(lib.FIN_VIEW_SIZE)

    def scroll_to(self, x: float, y: float) -> None:
        lib.fin_set(self.id, lib.FIN_SCROLL, x, y, 0.0, 0.0)

    def scroll_to_end(self) -> None:
        """To the bottom, as it will be after the next layout."""
        lib.fin_scroll_to_end(self.id)

    def reveal(self, inside: Control) -> None:
        """Scrolls so that a control inside it shows."""
        lib.fin_reveal(self.id, inside.id)


class RowsControl(Scroll):
    """What Finlet asks about the rows of a list (ListView)."""

    def count(self) -> int:
        return 0

    def row_width(self) -> float:
        """The least width that a row needs."""
        return 0.0

    def height_of(self, i: int, width: float) -> float:
        """With `wrap`: how high row `i` is in this width."""
        h: float = lib.fin_list_own_height(self.id, i, width)
        return h

    def draw_row(
        self, p: Painter, i: int, x: float, y: float, width: float, height: float, states: int
    ) -> None:
        lib.fin_list_own_row(self.id, i, x, y, width, height, states)


# ---- what Finlet calls ----


def _event(e: Annotated[ffi.CData, "const fin_event *"]) -> UIEvent:
    v = UIEvent(KINDS[e.kind])
    v.phase = PHASES[e.phase]
    v.window = e.window
    v.time = e.time
    v.mods = e.mods
    kind: int = e.kind
    if kind < lib.FIN_FOCUS or kind >= lib.FIN_FILES_OVER:
        v.x = e.x
        v.y = e.y
        v.start_x = e.start_x
        v.start_y = e.start_y
        v.delta_x = e.delta_x
        v.delta_y = e.delta_y
        v.pointer = e.pointer
        v.pointer_kind = POINTERS[e.pointer_kind]
        v.button = BUTTONS[e.button]
        v.clicks = e.clicks
        v.pressure = e.pressure
        v.source = controls.get(e.source)
        if v.source is not None:
            v.payload = v.source.payload
        v.accepted = e.accepted != 0
        if kind == lib.FIN_FILES_DROP:
            v.files = ffi.string(e.text).decode().split("\n")
    else:
        code: int = e.key
        if code != 0:
            v.key = ffi.string(lib.fin_key_name(code)).decode()
        point: int = e.codepoint
        if point != 0:
            v.character = chr(point)
        v.repeat = e.repeat != 0
        v.cursor = e.cursor
        v.selection = e.selection
        if kind >= lib.FIN_TEXT:
            v.text = ffi.string(e.text).decode()
    v.target = controls.get(e.target)
    return v


@ffi.def_extern()
def finlet_event(control: int, user: int, e: Annotated[ffi.CData, "const fin_event *"]) -> int:
    c = controls.get(control)
    if c is None:
        return 0
    v = _event(e)
    if v.phase == "capture":
        return 1 if c.ui_event_capture(v) else 0
    if c.on_files is not None and v.kind in ("files_over", "files_leave", "files_drop"):
        return 1 if _files(c, v) else 0
    return 1 if c.ui_event(v) else 0


def _files(c: Control, e: UIEvent) -> bool:
    if c.ui_event(e):
        return True
    c.set_state("files", e.kind == "files_over")
    on_files = c.on_files
    if e.kind == "files_drop" and on_files is not None:
        on_files(e.files)
    return True


@ffi.def_extern()
def finlet_measure(control: int, user: int, width: float) -> Annotated[ffi.CData, "fin_vec2"]:
    out = ffi.new("fin_vec2 *")
    c = controls.get(control)
    if c is not None:
        w, h = c.content_size(width)
        out.x = w
        out.y = h
    return out[0]


@ffi.def_extern()
def finlet_arrange(
    control: int, user: int, x: float, y: float, width: float, height: float
) -> None:
    c = controls.get(control)
    if c is not None:
        c.arrange(x, y, width, height)


@ffi.def_extern()
def finlet_draw(control: int, user: int, width: float, height: float, over: int) -> None:
    c = controls.get(control)
    if c is None:
        return
    if over != 0:
        c.draw_over(painter)
    else:
        c.draw(painter)


@ffi.def_extern(error=0)
def finlet_has_point(control: int, user: int, x: float, y: float) -> int:
    c = controls.get(control)
    return 1 if c is not None and c.has_point(x, y) else 0


@ffi.def_extern()
def finlet_told(
    control: int,
    user: int,
    what: int,
    a: float,
    b: float,
    text: Annotated[ffi.CData, "const char *"],
) -> None:
    c = controls.get(control)
    if c is None:
        c = gone.get(control)
    if c is not None:
        c.told(what, a, b, ffi.string(text).decode())


@ffi.def_extern(error=0.0)
def finlet_ask_row(control: int, user: int, what: int, row: int, width: float) -> float:
    c = controls.get(control)
    if not isinstance(c, RowsControl):
        return 0.0
    if what == lib.FIN_ROWS_COUNT:
        return float(c.count())
    return c.row_width() if what == lib.FIN_ROWS_WIDTH else c.height_of(row, width)


@ffi.def_extern()
def finlet_draw_row(
    control: int,
    user: int,
    row: int,
    x: float,
    y: float,
    width: float,
    height: float,
    states: int,
) -> None:
    c = controls.get(control)
    if isinstance(c, RowsControl):
        c.draw_row(painter, row, x, y, width, height, states)


@ffi.def_extern()
def finlet_destroyed(control: int, user: int) -> None:
    _own.pop(control, None)
    forget_motions(control)
    c = controls.pop(control, None)
    if c is not None:
        for part in c.children:
            if part._part:  # (nobody else tells of these)
                controls.pop(part.id, None)
        if c.told_late:
            gone[control] = c
        c.on_destroyed()


class Shortcut:
    """Keys that do something, until `remove`: "ctrl+s" (Command on a Mac). With a scope, only while
    the focus is in it; with an owner, only in the owner's window."""

    def __init__(
        self,
        keys: str,
        action: Callable[[], None],
        scope: Control | None = None,
        *,
        owner: Control | None = None,
    ) -> None:
        self.keys = keys
        self.action = action
        self.owner = owner
        self.enabled = True
        mods = 0
        parts = keys.lower().split("+")
        if keys.endswith("+"):  # "ctrl++"
            parts = keys.lower()[:-2].split("+") if len(keys) > 1 else []
            parts.append("+")
        for name in parts[:-1]:
            if name in ("ctrl", "cmd", "primary"):
                mods |= PRIMARY
            elif name == "shift":
                mods |= SHIFT
            elif name == "alt":
                mods |= ALT
            elif name == "super":
                mods |= SUPER
            else:
                raise ValueError(f"no key is held as {name!r}")
        last = parts[-1]
        character = 0
        key = 0
        if len(last) == 1:
            character = ord(last)
        else:
            key = lib.fin_key(last.encode())
            if key == 0:
                raise ValueError(f"no key is named {last!r}")
        self.id: int = lib.fin_shortcut(
            character, key, mods, scope.id if scope is not None else 0, 0
        )
        shortcuts[self.id] = self

    def remove(self) -> None:
        lib.fin_shortcut_remove(self.id)
        shortcuts.pop(self.id, None)


shortcuts: dict[int, Shortcut] = {}


@ffi.def_extern()
def finlet_shortcut(shortcut: int, user: int, window: int) -> int:
    s = shortcuts.get(shortcut)
    if s is None or not s.enabled:
        return 0
    owner = s.owner
    if owner is not None and owner.window != window:
        return 0
    s.action()
    return 1
