"""Labels, buttons, pictures and the widgets that hold a value."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.app import animate, now, open_url
from finlet.control import (
    CALL_USUAL,
    CALL_WRAPS,
    Control,
    Painter,
    UIEvent,
    give_state,
    give_type,
    setup,
    style_name,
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
    ) -> None:
        super().__init__(type_name="Label", calls=CALL_USUAL | (CALL_WRAPS if wrap else 0))
        self._text = text
        self.align = align
        self.valign = valign
        self.wrap = wrap
        self.overflow = overflow
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)

    @property
    def text(self) -> str:
        return self._text

    @text.setter
    def text(self, text: str) -> None:
        if text != self._text:
            self._text = text
            self.mark_layout()

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        if self.wrap:
            return look.measure(self._text, max(width, 1.0) if width >= 0.0 else 0.0)
        w, h = look.measure(self._text)
        return (0.0 if self.overflow == "ellipsis" else w), h

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        p.text_box(
            self._text,
            x,
            y,
            w,
            h,
            self.text_look(),
            self.align,
            self.valign,
            self.wrap,
            self.overflow,
        )


class Button(Control):
    """Calls `on_press` when it is clicked, or confirmed with the keys."""

    def __init__(
        self, text: str = "", on_press: Callable[[], None] | None = None, *, classes: str = ""
    ) -> None:
        super().__init__(type_name="Button")
        self._text = text
        self._checked = False
        self.on_press = on_press
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)
        if classes:
            lib.fin_set_classes(self.id, classes.encode())

    @property
    def text(self) -> str:
        return self._text

    @text.setter
    def text(self, text: str) -> None:
        if text != self._text:
            self._text = text
            self.mark_layout()

    @property
    def checked(self) -> bool:
        """Drawn as pushed in: the tool in use."""
        return self._checked

    @checked.setter
    def checked(self, on: bool) -> None:
        self._checked = on
        self.set_state("checked", on)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        w, h = look.measure(self._text)
        return w, max(h, look.line_height)

    def press(self) -> None:
        on_press = self.on_press
        if on_press is not None:
            on_press()

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            self.press()
            return True
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        p.text_box(self._text, x, y, w, h, self.text_look(), "center", overflow="ellipsis")


class Link(Button):
    """Text to click: it calls `on_press`, or opens its `url`."""

    def __init__(
        self, text: str, on_press: Callable[[], None] | None = None, *, url: str = ""
    ) -> None:
        super().__init__(text, on_press)
        self.url = url
        give_type(self.id, "Link")
        setup(self.id, lib.FIN_CURSOR, 2.0)

    def press(self) -> None:
        if self.on_press is None and self.url:
            open_url(self.url)
        super().press()

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        p.focus_ring(self, 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        look = self.text_look()
        p.text_box(self.text, x, y, cw, ch, look, overflow="ellipsis")
        if self.hovered:
            tw, th = look.measure(self.text)
            p.rect(x, y + (ch + th) * 0.5, min(tw, cw), LINE, look.color)


class Selectable(Button):
    """A line of text that is chosen or not (`checked`); a click changes it."""

    def __init__(
        self, text: str, checked: bool = False, on_change: Callable[[bool], None] | None = None
    ) -> None:
        super().__init__(text)
        self.on_change = on_change
        self._checked = checked
        give_type(self.id, "Selectable")
        give_state(self.id, "checked", checked)

    def press(self) -> None:
        self.checked = not self.checked
        on_change = self.on_change
        if on_change is not None:
            on_change(self.checked)
        super().press()

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        p.focus_ring(self, 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        p.text_box(self.text, x, y, cw, ch, self.text_look(), overflow="ellipsis")


class ArrowButton(Button):
    """A small button with an arrow: "left", "right", "up" or "down"."""

    def __init__(
        self, direction: str = "right", on_press: Callable[[], None] | None = None
    ) -> None:
        super().__init__("", on_press, classes="arrow")
        self.direction = direction

    def content_size(self, width: float) -> tuple[float, float]:
        h = self.text_look().line_height
        return h, h

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        draw_arrow(p, self.direction, x + w * 0.5, y + h * 0.5, look.size * 0.3, look.color)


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
        super().__init__(text, wrap=wrap)
        give_type(self.id, "Bullet")
        lib.fin_style_set_sides(self.id, style_name("padding"), 18.0, 0.0, 0.0, 0.0)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        look = self.text_look()
        p.circle(8.0, self.content_rect[1] + look.size * 0.6, look.size * 0.16, look.color)


class Spinner(Control):
    """Turns while the program is busy."""

    def __init__(self) -> None:
        super().__init__(type_name="Spinner")
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 20.0)
        return t, t

    def draw(self, p: Painter) -> None:
        super().draw(p)
        w, h = self.width, self.height
        r = min(w, h) * 0.5 - 2.0
        turn = now() * 5.0 % (2.0 * math.pi)
        points: list[tuple[float, float]] = []
        for i in range(25):
            a = turn + 1.5 * math.pi * float(i) / 24.0
            points.append((w * 0.5 + r * math.cos(a), h * 0.5 + r * math.sin(a)))
        p.lines(points, 2.0, self.text_look().color)
        animate()


class EditSpan(Control):
    """A widget whose value the user changes: `on_edit_begin`, `on_change` for each change,
    `on_edit_end`. A slider's edit lasts from the press to the release. One undo step is one edit."""

    def __init__(self, type_name: str, calls: int = 19) -> None:
        super().__init__(type_name=type_name, calls=calls)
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


class Checkbox(EditSpan):
    """On or off, with a mark."""

    def __init__(
        self, text: str = "", checked: bool = False, on_change: Callable[[bool], None] | None = None
    ) -> None:
        super().__init__("Checkbox")
        self.text = text
        self.on_change = on_change
        self._checked = checked
        self._mixed = False
        give_state(self.id, "checked", checked)

    @property
    def checked(self) -> bool:
        return self._checked

    @checked.setter
    def checked(self, on: bool) -> None:
        self._checked = on
        self.set_state("checked", on)

    @property
    def mixed(self) -> bool:
        """Neither on nor off: what it stands for differs. A click turns it on."""
        return self._mixed

    @mixed.setter
    def mixed(self, on: bool) -> None:
        self._mixed = on
        self.set_state("mixed", on)

    def toggle(self) -> None:
        """As the user does it."""
        self.begin_edit()
        self.checked = self._mixed or not self._checked
        if self._mixed:
            self.mixed = False
        on_change = self.on_change
        if on_change is not None:
            on_change(self._checked)
        self.end_edit()

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        box = _box_size(look.size)
        if not self.text:
            return box, box
        w, h = look.measure(self.text)
        return box + self.style_number("gap", 8.0) + w, max(h, box)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            self.toggle()
            return True
        return False

    def draw_mark(self, p: Painter, x: float, y: float, box: float) -> None:
        p.box(self, "box", x, y, box, box)
        if self._mixed:
            c = self.style_color("border_color", 0xFFFFFFFF, "mark")
            p.rect(x + box * 0.25, y + box * 0.44, box * 0.5, max(2.0, box * 0.12), c)
        elif self._checked:
            c = self.style_color("border_color", 0xFFFFFFFF, "mark")
            points = [
                (x + box * 0.24, y + box * 0.52),
                (x + box * 0.43, y + box * 0.71),
                (x + box * 0.77, y + box * 0.31),
            ]
            p.lines(points, max(1.5, box * 0.12), c)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        box = _box_size(look.size)
        self.draw_mark(p, x, y + (h - box) * 0.5, box)
        if self.text:
            at = x + box + self.style_number("gap", 8.0)
            p.text_box(self.text, at, y, max(0.0, x + w - at), h, look)


def draw_edge(
    c: Control, p: Painter, part: str, x: float, y: float, w: float, h: float, radius: float
) -> None:
    """The style's border of a part whose shape the widget decides."""
    line = c.style_number("border_width", 0.0, part)
    if line > 0.0:
        p.outline(x, y, w, h, line, c.style_color("border_color", 0, part), radius)


def _box_size(size: float) -> float:
    return float(round(size * 1.15))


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
            b.set_state("checked", b.value == value)

    def choose(self, value: str) -> None:
        """As the user does it."""
        if value != self._value:
            self.value = value
            on_change = self.on_change
            if on_change is not None:
                on_change(value)


def draw_choice(c: Control, p: Painter, x: float, y: float, box: float, on: bool) -> None:
    """The mark of a radio button."""
    r = box * 0.5
    p.circle(x + r, y + r, r, c.style_color("background", 0, "ring"))
    draw_edge(c, p, "ring", x, y, box, box, r)
    if on:
        p.circle(x + r, y + r, r * 0.42, c.style_color("background", 0xFFFFFFFF, "dot"))


class RadioButton(Control):
    """One of the choices of a RadioGroup. `value` is its text unless it is given."""

    def __init__(self, text: str, group: RadioGroup, value: str = "") -> None:
        super().__init__(type_name="RadioButton")
        self.text = text
        self.group = group
        self.value = value if value else text
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)
        group.buttons.append(self)
        give_state(self.id, "checked", group.value == self.value)

    def on_destroyed(self) -> None:
        self.group.buttons.remove(self)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        box = _box_size(look.size)
        w, h = look.measure(self.text)
        return box + self.style_number("gap", 8.0) + w, max(h, box)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            self.group.choose(self.value)
            return True
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        box = _box_size(look.size)
        draw_choice(self, p, x, y + (h - box) * 0.5, box, self.group.value == self.value)
        at = x + box + self.style_number("gap", 8.0)
        p.text_box(self.text, at, y, max(0.0, x + w - at), h, look)


class Toggle(Checkbox):
    """On or off, as a switch."""

    def __init__(
        self, text: str = "", on: bool = False, on_change: Callable[[bool], None] | None = None
    ) -> None:
        super().__init__(text, on, on_change)
        self._place = 1.0 if on else 0.0
        self._last = -1.0
        give_type(self.id, "Toggle")

    @property
    def on(self) -> bool:
        return self.checked

    @on.setter
    def on(self, on: bool) -> None:
        self.checked = on

    def _track(self, size: float) -> tuple[float, float]:
        h = float(round(size * 1.2))
        return float(round(h * 1.8)), h

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        tw, th = self._track(look.size)
        if not self.text:
            return tw, th
        w, h = look.measure(self.text)
        return tw + self.style_number("gap", 8.0) + w, max(h, th)

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        p.focus_ring(self, 0.0, 0.0, w, h)
        look = self.text_look()
        tw, th = self._track(look.size)
        x, y, cw, ch = self.content_rect
        top = y + (ch - th) * 0.5
        goal = 1.0 if self.checked else 0.0
        time = now()
        if self._place != goal:
            ease = self.style_number("ease", 0.12)
            step = (
                (time - self._last) / ease
                if ease > 0.0 and self._last >= 0.0
                else (1.0 if ease <= 0.0 else 0.0)
            )
            self._place = (
                min(goal, self._place + step)
                if goal > self._place
                else max(goal, self._place - step)
            )
            self._last = time if self._place != goal else -1.0
            animate()
        p.rect(x, top, tw, th, self.style_color("background", 0, "track"), th * 0.5)
        draw_edge(self, p, "track", x, top, tw, th, th * 0.5)
        r = th * 0.5 - 2.0
        p.circle(
            x + 2.0 + r + self._place * (tw - th),
            top + th * 0.5,
            r,
            self.style_color("background", 0, "knob"),
        )
        if self.text:
            at = x + tw + self.style_number("gap", 8.0)
            p.text_box(self.text, at, y, max(0.0, x + cw - at), ch, look)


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
        super().__init__("Slider")
        if logarithmic and min <= 0.0:
            raise ValueError("a logarithmic slider begins above 0")
        self.vertical = vertical
        self.logarithmic = logarithmic
        self.min = min
        self.max = max
        self.step = step
        self.on_change = on_change
        self.value = value

    @property
    def fraction(self) -> float:
        """How far along the value is: 0 to 1."""
        span = self.max - self.min
        if span <= 0.0:
            return 0.0
        value = min(max(self.value, self.min), self.max)
        if self.logarithmic:
            return math.log(value / self.min) / math.log(self.max / self.min)
        return (value - self.min) / span

    def value_at(self, fraction: float) -> float:
        """The value that far along."""
        f = min(max(fraction, 0.0), 1.0)
        if self.logarithmic:
            return self.min * math.pow(self.max / self.min, f)
        return self.min + (self.max - self.min) * f

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 20.0)
        return (t, t * 4.0) if self.vertical else (t * 4.0, t)

    def choose(self, value: float) -> None:
        """As the user does it."""
        v = snapped(value, self.min, self.max, self.step)
        if v != self.value:
            self.value = v
            on_change = self.on_change
            if on_change is not None:
                on_change(v)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind in ("down", "drag"):
            if e.button != "left":
                return False
            self.begin_edit()
            if self.vertical:
                r = self.width * 0.5
                self.choose(self.value_at(1.0 - (e.y - r) / max(self.height - 2.0 * r, 1.0)))
            else:
                r = self.height * 0.5
                self.choose(self.value_at((e.x - r) / max(self.width - 2.0 * r, 1.0)))
            return True
        if e.kind == "up" or e.kind == "cancel":
            self.end_edit()
            return True
        if e.kind == "drag_start" or e.kind == "click":
            return True
        if e.kind == "key" and not e.ctrl and not e.alt:
            to = self.value
            if e.key in ("left", "down", "right", "up"):
                way = -1.0 if e.key in ("left", "down") else 1.0
                if self.step > 0.0:
                    to += way * self.step
                else:
                    to = self.value_at(self.fraction + way * 0.05)
            elif e.key == "home":
                to = self.min
            elif e.key == "end":
                to = self.max
            else:
                return False
            self.begin_edit()
            self.choose(to)
            return True
        if e.kind == "key_up" or e.kind == "blur":
            self.end_edit()
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        w, h = self.width, self.height
        t = self.style_number("track_height", 6.0)
        if self.vertical:
            r = w * 0.5
            at = h - r - self.fraction * max(h - 2.0 * r, 0.0)
            left = (w - t) * 0.5
            p.rect(left, 0.0, t, h, self.style_color("background", 0, "track"), t * 0.5)
            draw_edge(self, p, "track", left, 0.0, t, h, t * 0.5)
            p.rect(left, at, t, h - at, self.style_color("background", 0, "fill"), t * 0.5)
            draw_knob(self, p, r, at, r - 2.0)
            return
        r = h * 0.5
        at = r + self.fraction * max(w - 2.0 * r, 0.0)
        top = (h - t) * 0.5
        p.rect(0.0, top, w, t, self.style_color("background", 0, "track"), t * 0.5)
        draw_edge(self, p, "track", 0.0, top, w, t, t * 0.5)
        p.rect(0.0, top, at, t, self.style_color("background", 0, "fill"), t * 0.5)
        draw_knob(self, p, at, r, r - 2.0)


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
        super().__init__("Slider")
        self.low = low
        self.high = high
        self.min = min
        self.max = max
        self.step = step
        self.on_change = on_change
        self._upper = True  # which end moves

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 20.0)
        return t * 5.0, t

    def _fraction(self, value: float) -> float:
        span = self.max - self.min
        return min(max((value - self.min) / span, 0.0), 1.0) if span > 0.0 else 0.0

    def choose(self, value: float) -> None:
        """Moves the end that is in hand, up to the other one, as the user does it."""
        v = snapped(value, self.min, self.max, self.step)
        low = self.low if self._upper else min(v, self.high)
        high = max(v, self.low) if self._upper else self.high
        if low != self.low or high != self.high:
            self.low = low
            self.high = high
            on_change = self.on_change
            if on_change is not None:
                on_change(low, high)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind in ("down", "drag"):
            if e.button != "left":
                return False
            r = self.height * 0.5
            f = min(max((e.x - r) / max(self.width - 2.0 * r, 1.0), 0.0), 1.0)
            v = self.min + (self.max - self.min) * f
            if e.kind == "down":
                self.begin_edit()
                self._upper = v > self.high or abs(v - self.high) < abs(v - self.low)
                if self.low == self.high:
                    self._upper = v >= self.high
            self.choose(v)
            return True
        if e.kind == "up" or e.kind == "cancel":
            self.end_edit()
            return True
        if e.kind == "drag_start" or e.kind == "click":
            return True
        if e.kind == "key" and e.key in ("left", "right", "down", "up") and not e.ctrl:
            by = self.step if self.step > 0.0 else (self.max - self.min) * 0.05
            self.begin_edit()
            now_at = self.high if self._upper else self.low
            self.choose(now_at + (by if e.key in ("right", "up") else -by))
            return True
        if e.kind == "key_up" or e.kind == "blur":
            self.end_edit()
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        w, h = self.width, self.height
        t = self.style_number("track_height", 6.0)
        r = h * 0.5
        room = max(w - 2.0 * r, 0.0)
        a = r + self._fraction(self.low) * room
        b = r + self._fraction(self.high) * room
        top = (h - t) * 0.5
        p.rect(0.0, top, w, t, self.style_color("background", 0, "track"), t * 0.5)
        draw_edge(self, p, "track", 0.0, top, w, t, t * 0.5)
        p.rect(a, top, b - a, t, self.style_color("background", 0, "fill"))
        draw_knob(self, p, a, r, r - 2.0)
        draw_knob(self, p, b, r, r - 2.0)


class ProgressBar(Control):
    """How far something is: 0 to 1, with a text over it if there is one. `busy`: nobody knows how
    far, and a piece runs along it."""

    def __init__(self, value: float = 0.0, text: str = "", *, busy: bool = False) -> None:
        super().__init__(type_name="ProgressBar")
        self.value = value
        self.text = text
        self.busy = busy

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 12.0)
        if not self.text:
            return t * 4.0, t
        w, h = self.text_look().measure(self.text)
        return w + 8.0, max(t, h + 4.0)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        w, h = self.width, self.height
        color = self.style_color("background", 0, "fill")
        radius = self.style_number("radius")
        full = 0.0 if self.busy else w * min(max(self.value, 0.0), 1.0)
        if self.busy:
            at = now() * 0.7 % 1.3 - 0.3
            a = max(at, 0.0) * w
            b = min(at + 0.3, 1.0) * w
            if b > a:
                p.rect(a, 0.0, b - a, h, color, radius)
            animate()
        elif full > 0.0:
            p.rect(0.0, 0.0, full, h, color, radius)
        if self.text:  # in the colour of what it is on
            room = max(w - 8.0, 0.0)
            p.clip(full, 0.0, w - full, h)
            p.text_box(self.text, 4.0, 0.0, room, h, self.text_look(), "center")
            p.unclip()
            p.clip(0.0, 0.0, full, h)
            p.text_box(self.text, 4.0, 0.0, room, h, self.text_look("fill"), "center")
            p.unclip()


class Separator(Control):
    """A thin line across a row or a column; one across a column may have a heading in it."""

    def __init__(self, vertical: bool = False, text: str = "") -> None:
        super().__init__(type_name="MenuSeparator")
        self.vertical = vertical
        self.text = text
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 9.0)
        if self.text:
            w, h = self.text_look().measure(self.text)
            return w + 40.0, max(t, h + 4.0)
        return t, t

    def draw(self, p: Painter) -> None:
        c = self.style_color("background", 0)
        if self.text:
            look = self.text_look()
            w, h = self.width, self.height
            y = float(round(h * 0.5))
            end = 16.0 + look.width(self.text)
            p.rect(2.0, y, 8.0, LINE, c)
            p.text_box(self.text, 16.0, 0.0, max(w - 16.0, 0.0), h, look, overflow="ellipsis")
            p.rect(end + 6.0, y, max(w - end - 8.0, 0.0), LINE, c)
            return
        if self.vertical:
            p.rect(float(round(self.width * 0.5)), 2.0, LINE, max(self.height - 4.0, 0.0), c)
        else:
            p.rect(2.0, float(round(self.height * 0.5)), max(self.width - 4.0, 0.0), LINE, c)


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
