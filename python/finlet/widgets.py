"""Labels, buttons and the widgets that hold a value. They are Finlet's own, in C++ (widgets.hpp);
here are their names for a program, and what it wants to be called for."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.app import open_url
from finlet.control import (
    CALL_USUAL,
    Control,
    Painter,
    get_flag,
    get_number,
    get_text,
    give_classes,
    give_sides,
    no_calls,
    put_number,
    put_text,
    setup,
)

LINE: Final = 1.0


class Label(Control):
    """Text. `overflow` says what happens to what does not fit: visible, clip or ellipsis."""

    def __init__(
        self,
        text: str = "",
        *,
        align: str = "left",
        valign: str = "center",
        wrap: bool = False,
        overflow: str = "visible",
        kind: str = "Label",
    ) -> None:
        super().__init__(kind=kind)
        put_text(self.id, "text", text)
        put_text(self.id, "align", align)
        put_text(self.id, "valign", valign)
        put_number(self.id, "wrap", 1.0 if wrap else 0.0)
        put_text(self.id, "overflow", overflow)
        if type(self) is Label:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def align(self) -> str:
        return get_text(self.id, "align")

    @align.setter
    def align(self, value: str) -> None:
        put_text(self.id, "align", value)

    @property
    def valign(self) -> str:
        return get_text(self.id, "valign")

    @valign.setter
    def valign(self, value: str) -> None:
        put_text(self.id, "valign", value)

    @property
    def wrap(self) -> bool:
        return get_flag(self.id, "wrap")

    @wrap.setter
    def wrap(self, on: bool) -> None:
        put_number(self.id, "wrap", 1.0 if on else 0.0)

    @property
    def overflow(self) -> str:
        return get_text(self.id, "overflow")

    @overflow.setter
    def overflow(self, value: str) -> None:
        put_text(self.id, "overflow", value)


class Button(Control):
    """Calls `on_press` when it is clicked, or confirmed with the keys. `classes="primary"` makes it
    the one that stands out."""

    def __init__(
        self,
        text: str = "",
        on_press: Callable[[], None] | None = None,
        *,
        classes: str = "",
        kind: str = "Button",
    ) -> None:
        super().__init__(kind=kind)
        self.on_press = on_press
        put_text(self.id, "text", text)
        if classes:
            give_classes(self.id, classes)
        if type(self) is Button:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def checked(self) -> bool:
        """Drawn as pushed in: the tool in use."""
        return get_flag(self.id, "checked")

    @checked.setter
    def checked(self, on: bool) -> None:
        put_number(self.id, "checked", 1.0 if on else 0.0)

    def press(self) -> None:
        on_press = self.on_press
        if on_press is not None:
            on_press()

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_PRESS:
            self.press()


class Link(Button):
    """Text to click: it calls `on_press`, or opens its `url`."""

    def __init__(
        self, text: str, on_press: Callable[[], None] | None = None, *, url: str = ""
    ) -> None:
        super().__init__(text, on_press, kind="Link")
        put_text(self.id, "url", url)
        if type(self) is Link:
            no_calls(self.id)

    @property
    def url(self) -> str:
        return get_text(self.id, "url")

    @url.setter
    def url(self, value: str) -> None:
        put_text(self.id, "url", value)

    def press(self) -> None:
        if self.on_press is None and self.url:
            open_url(self.url)
        super().press()


class Selectable(Button):
    """A line of text that is chosen or not (`checked`); a click changes it."""

    def __init__(
        self, text: str, checked: bool = False, on_change: Callable[[bool], None] | None = None
    ) -> None:
        super().__init__(text, kind="Selectable")
        self.on_change = on_change
        put_number(self.id, "checked", 1.0 if checked else 0.0)
        if type(self) is Selectable:
            no_calls(self.id)

    def press(self) -> None:
        """As the user does it."""
        self.act("press", 0.0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        on_press = self.on_press
        if what == lib.FIN_TOLD_CHANGE and on_change is not None:
            on_change(a != 0.0)
        elif what == lib.FIN_TOLD_PRESS and on_press is not None:
            on_press()


class ArrowButton(Button):
    """A small button with an arrow: "left", "right", "up" or "down"."""

    def __init__(
        self, direction: str = "right", on_press: Callable[[], None] | None = None
    ) -> None:
        super().__init__(
            "",
            on_press,
            classes="arrow",
            kind="ArrowButton",
        )
        put_text(self.id, "direction", direction)
        if type(self) is ArrowButton:
            no_calls(self.id)

    @property
    def direction(self) -> str:
        return get_text(self.id, "direction")

    @direction.setter
    def direction(self, value: str) -> None:
        put_text(self.id, "direction", value)


def draw_arrow(p: Painter, direction: str, x: float, y: float, r: float, color: int) -> None:
    """A filled triangle around a point."""
    s = r * 0.6
    if direction == "left":
        points = [(x + s, y - r), (x + s, y + r), (x - s, y)]
    elif direction == "up":
        points = [(x - r, y + s), (x, y - s), (x + r, y + s)]
    elif direction == "down":
        points = [(x - r, y - s), (x + r, y - s), (x, y + s)]
    else:
        points = [(x - s, y - r), (x + s, y), (x - s, y + r)]
    p.shape(points, color)


def draw_cross(p: Painter, x: float, y: float, r: float, color: int) -> None:
    """What closes something."""
    p.lines([(x - r, y - r), (x + r, y + r)], 1.4, color)
    p.lines([(x + r, y - r), (x - r, y + r)], 1.4, color)


class Bullet(Label):
    """A line of a list, with a dot before it."""

    def __init__(self, text: str = "", wrap: bool = False) -> None:
        super().__init__(text, wrap=wrap, kind="Bullet")
        give_sides(self.id, "padding", 18.0, 0.0, 0.0, 0.0)
        if type(self) is Bullet:
            no_calls(self.id)


class Spinner(Control):
    """Turns while the program is busy."""

    def __init__(self) -> None:
        super().__init__(kind="Spinner")
        if type(self) is Spinner:
            no_calls(self.id)


class EditSpan(Control):
    """A widget whose value the user changes: `on_edit_begin`, `on_change` for each change,
    `on_edit_end`. A slider's edit lasts from the press to the release. One undo step is one edit."""

    def __init__(self, type_name: str, calls: int = 19, kind: str = "") -> None:
        super().__init__(type_name=type_name, calls=calls, kind=kind)
        self.on_edit_begin: Callable[[], None] | None = None
        self.on_edit_end: Callable[[], None] | None = None
        self.editing = False
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    def begin_edit(self) -> None:
        if not self.editing:
            self.editing = True
            on_edit_begin = self.on_edit_begin
            if on_edit_begin is not None:
                on_edit_begin()

    def end_edit(self) -> None:
        if self.editing:
            self.editing = False
            on_edit_end = self.on_edit_end
            if on_edit_end is not None:
                on_edit_end()

    def changed(self) -> None:
        """Tells the program: a widget calls its `on_change` here."""

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_EDIT_BEGIN:
            self.begin_edit()
        elif what == lib.FIN_TOLD_EDIT_END:
            self.end_edit()


class Checkbox(EditSpan):
    """On or off, with a mark."""

    def __init__(
        self,
        text: str = "",
        checked: bool = False,
        on_change: Callable[[bool], None] | None = None,
        *,
        kind: str = "Checkbox",
    ) -> None:
        super().__init__("", CALL_USUAL, kind)
        self.on_change = on_change
        self._on = "on" if kind == "Toggle" else "checked"
        put_text(self.id, "text", text)
        put_number(self.id, self._on, 1.0 if checked else 0.0)
        if type(self) is Checkbox:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def checked(self) -> bool:
        return get_flag(self.id, self._on)

    @checked.setter
    def checked(self, on: bool) -> None:
        put_number(self.id, self._on, 1.0 if on else 0.0)

    @property
    def mixed(self) -> bool:
        """Neither on nor off: what it stands for differs. A click turns it on."""
        return get_flag(self.id, "mixed")

    @mixed.setter
    def mixed(self, on: bool) -> None:
        put_number(self.id, "mixed", 1.0 if on else 0.0)

    def toggle(self) -> None:
        """As the user does it."""
        self.act("toggle", 0.0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what != lib.FIN_TOLD_CHANGE:
            super().told(what, a, b, text)
        elif on_change is not None:
            on_change(a != 0.0)


def draw_edge(
    c: Control, p: Painter, part: str, x: float, y: float, w: float, h: float, radius: float
) -> None:
    """The style's border of a part whose shape the widget decides."""
    line = c.style_number("border_width", 0.0, part)
    if line > 0.0:
        p.outline(x, y, w, h, line, c.style_color("border_color", 0, part), radius)


class RadioGroup:
    """The choice that RadioButtons share: one of them is on."""

    def __init__(self, value: str = "", on_change: Callable[[str], None] | None = None) -> None:
        self._value = value
        self.on_change = on_change
        self.buttons: list[RadioButton] = []

    @property
    def value(self) -> str:
        return self._value

    @value.setter
    def value(self, value: str) -> None:
        self._value = value
        for b in self.buttons:
            lib.fin_widget_choose(b.id, value.encode())

    def choose(self, value: str) -> None:
        """As the user does it."""
        if value != self._value:
            self.value = value
            on_change = self.on_change
            if on_change is not None:
                on_change(value)


class RadioButton(Control):
    """One of the choices of a RadioGroup. `value` is its text unless it is given."""

    def __init__(self, text: str, group: RadioGroup, value: str = "") -> None:
        super().__init__(kind="RadioButton")
        self.group = group
        put_text(self.id, "text", text)
        put_text(self.id, "value", value)
        lib.fin_widget_choose(self.id, group.value.encode())
        group.buttons.append(self)
        if type(self) is RadioButton:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def value(self) -> str:
        own = get_text(self.id, "value")
        return own if own else self.text

    @value.setter
    def value(self, value: str) -> None:
        put_text(self.id, "value", value)

    def on_destroyed(self) -> None:
        self.group.buttons.remove(self)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_CHANGE:
            self.group.choose(text)


class Toggle(Checkbox):
    """On or off, as a switch."""

    def __init__(
        self, text: str = "", on: bool = False, on_change: Callable[[bool], None] | None = None
    ) -> None:
        super().__init__(text, on, on_change, kind="Toggle")
        if type(self) is Toggle:
            no_calls(self.id)

    @property
    def on(self) -> bool:
        return self.checked

    @on.setter
    def on(self, on: bool) -> None:
        self.checked = on


def snapped(value: float, low: float, high: float, step: float) -> float:
    if step > 0.0:
        value = low + round((value - low) / step) * step
    return min(max(value, low), high)


class Slider(EditSpan):
    """A number between `min` and `max`, in steps when `step` is not 0. `vertical`: upwards.
    `logarithmic`: each part of the way multiplies it by as much; `min` is then above 0."""

    def __init__(
        self,
        value: float = 0.0,
        min: float = 0.0,
        max: float = 1.0,
        step: float = 0.0,
        on_change: Callable[[float], None] | None = None,
        *,
        vertical: bool = False,
        logarithmic: bool = False,
    ) -> None:
        super().__init__("", CALL_USUAL, "Slider")
        if logarithmic and min <= 0.0:
            raise ValueError("a logarithmic slider begins above 0")
        self.on_change = on_change
        put_number(self.id, "min", min)
        put_number(self.id, "max", max)
        put_number(self.id, "step", step)
        put_number(self.id, "value", value)
        put_number(self.id, "vertical", 1.0 if vertical else 0.0)
        put_number(self.id, "logarithmic", 1.0 if logarithmic else 0.0)
        if type(self) is Slider:
            no_calls(self.id)

    @property
    def value(self) -> float:
        return get_number(self.id, "value")

    @value.setter
    def value(self, value: float) -> None:
        put_number(self.id, "value", value)

    @property
    def min(self) -> float:
        return get_number(self.id, "min")

    @min.setter
    def min(self, value: float) -> None:
        put_number(self.id, "min", value)

    @property
    def max(self) -> float:
        return get_number(self.id, "max")

    @max.setter
    def max(self, value: float) -> None:
        put_number(self.id, "max", value)

    @property
    def step(self) -> float:
        return get_number(self.id, "step")

    @step.setter
    def step(self, value: float) -> None:
        put_number(self.id, "step", value)

    @property
    def vertical(self) -> bool:
        return get_flag(self.id, "vertical")

    @vertical.setter
    def vertical(self, on: bool) -> None:
        put_number(self.id, "vertical", 1.0 if on else 0.0)

    @property
    def logarithmic(self) -> bool:
        return get_flag(self.id, "logarithmic")

    @logarithmic.setter
    def logarithmic(self, on: bool) -> None:
        put_number(self.id, "logarithmic", 1.0 if on else 0.0)

    @property
    def fraction(self) -> float:
        """How far along the value is: 0 to 1."""
        low, high = self.min, self.max
        if high <= low:
            return 0.0
        value = min(max(self.value, low), high)
        if self.logarithmic:
            return math.log(value / low) / math.log(high / low)
        return (value - low) / (high - low)

    def value_at(self, fraction: float) -> float:
        """The value that far along."""
        f = min(max(fraction, 0.0), 1.0)
        low, high = self.min, self.max
        if self.logarithmic:
            return low * math.pow(high / low, f)
        return low + (high - low) * f

    def choose(self, value: float) -> None:
        """As the user does it."""
        self.act("choose", value)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what != lib.FIN_TOLD_CHANGE:
            super().told(what, a, b, text)
        elif on_change is not None:
            on_change(a)


def draw_knob(c: Control, p: Painter, x: float, y: float, r: float) -> None:
    """The style's part "knob", round."""
    p.circle(x, y, r, c.style_color("background", 0xFFFFFFFF, "knob"))
    line = c.style_number("border_width", 0.0, "knob")
    if line > 0.0:
        p.ring(x, y, r, line, c.style_color("border_color", 0, "knob"))


class RangeSlider(EditSpan):
    """Two numbers between `min` and `max`, the ends of a range. The pointer moves the nearer one,
    and the keys the one that was moved last."""

    def __init__(
        self,
        low: float = 0.0,
        high: float = 1.0,
        min: float = 0.0,
        max: float = 1.0,
        step: float = 0.0,
        on_change: Callable[[float, float], None] | None = None,
    ) -> None:
        super().__init__("", CALL_USUAL, "RangeSlider")
        self.on_change = on_change
        put_number(self.id, "low", low)
        put_number(self.id, "high", high)
        put_number(self.id, "min", min)
        put_number(self.id, "max", max)
        put_number(self.id, "step", step)
        if type(self) is RangeSlider:
            no_calls(self.id)

    @property
    def low(self) -> float:
        return get_number(self.id, "low")

    @low.setter
    def low(self, value: float) -> None:
        put_number(self.id, "low", value)

    @property
    def high(self) -> float:
        return get_number(self.id, "high")

    @high.setter
    def high(self, value: float) -> None:
        put_number(self.id, "high", value)

    @property
    def min(self) -> float:
        return get_number(self.id, "min")

    @min.setter
    def min(self, value: float) -> None:
        put_number(self.id, "min", value)

    @property
    def max(self) -> float:
        return get_number(self.id, "max")

    @max.setter
    def max(self, value: float) -> None:
        put_number(self.id, "max", value)

    @property
    def step(self) -> float:
        return get_number(self.id, "step")

    @step.setter
    def step(self, value: float) -> None:
        put_number(self.id, "step", value)

    def choose(self, value: float) -> None:
        """Moves the end that is in hand, up to the other one, as the user does it."""
        self.act("choose", value)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what != lib.FIN_TOLD_CHANGE:
            super().told(what, a, b, text)
        elif on_change is not None:
            on_change(a, b)


class ProgressBar(Control):
    """How far something is: 0 to 1, with a text over it if there is one. `busy`: nobody knows how
    far, and a piece runs along it."""

    def __init__(self, value: float = 0.0, text: str = "", *, busy: bool = False) -> None:
        super().__init__(kind="ProgressBar")
        put_number(self.id, "value", value)
        put_text(self.id, "text", text)
        put_number(self.id, "busy", 1.0 if busy else 0.0)
        if type(self) is ProgressBar:
            no_calls(self.id)

    @property
    def value(self) -> float:
        return get_number(self.id, "value")

    @value.setter
    def value(self, value: float) -> None:
        put_number(self.id, "value", value)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def busy(self) -> bool:
        return get_flag(self.id, "busy")

    @busy.setter
    def busy(self, on: bool) -> None:
        put_number(self.id, "busy", 1.0 if on else 0.0)


class Separator(Control):
    """A thin line across a row or a column; one across a column may have a heading in it."""

    def __init__(self, vertical: bool = False, text: str = "") -> None:
        super().__init__(kind="Separator")
        put_number(self.id, "vertical", 1.0 if vertical else 0.0)
        put_text(self.id, "text", text)
        if type(self) is Separator:
            no_calls(self.id)

    @property
    def vertical(self) -> bool:
        return get_flag(self.id, "vertical")

    @vertical.setter
    def vertical(self, on: bool) -> None:
        put_number(self.id, "vertical", 1.0 if on else 0.0)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)


class Drawing(Control):
    """A control that a function draws: Drawing(40.0, 40.0, lambda p, w, h: p.circle(...))."""

    def __init__(
        self,
        width: float,
        height: float,
        paint: Callable[[Painter, float, float], None],
        *,
        takes_mouse: bool = False,
    ) -> None:
        super().__init__(0.0, 0.0, width, height)
        self.paint = paint
        setup(self.id, lib.FIN_TAKES_POINTER, 1.0 if takes_mouse else 0.0)

    def draw(self, p: Painter) -> None:
        self.paint(p, self.width, self.height)
