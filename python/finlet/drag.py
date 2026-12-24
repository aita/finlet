"""Numbers that a drag changes: DragNumber, AngleField, and VectorField for several."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.control import HBox, Painter, UIEvent, adopt, give_type, setup
from finlet.field import NumberField, number_text

AXES: Final = ("X ", "Y ", "Z ", "W ")


class DragNumber(NumberField):
    """A number to drag sideways: `speed` for each pixel, ten times that with Shift, a tenth with
    Alt. A click, or Enter, lets the user type it instead."""

    def __init__(
        self,
        value: float = 0.0,
        min: float = -1.0e15,
        max: float = 1.0e15,
        speed: float = 1.0,
        digits: int = 0,
        on_value: Callable[[float], None] | None = None,
        *,
        prefix: str = "",
        suffix: str = "",
    ) -> None:
        super().__init__(value, min, max, speed, digits, on_value)
        self.prefix = prefix
        self.suffix = suffix
        self.typing = False
        self._from = 0.0  # the value when the drag began, and where that was
        self._from_x = 0.0
        self._dragged = False
        give_type(self.id, "DragNumber")
        setup(self.id, lib.FIN_CURSOR, 8.0)

    @property
    def shown_text(self) -> str:
        """The value, with what goes before and after it."""
        return self.prefix + number_text(self.value, self.digits) + self.suffix

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        return max(look.width(self.shown_text), look.size * 3.0), look.line_height

    def start_typing(self) -> None:
        if not self.typing:
            self.typing = True
            self.set_cursor("text")
            self.text = number_text(self.value, self.digits)
            self.grab_focus()
            self.select_all()

    def _stop_typing(self) -> None:
        if self.typing:
            self.typing = False
            self.set_cursor("resize_ew")

    def submit(self) -> None:
        super().submit()
        self._stop_typing()

    def ui_event(self, e: UIEvent) -> bool:
        kind = e.kind
        if kind == "blur":
            taken = super().ui_event(e)
            self._stop_typing()
            return taken
        if self.typing:
            if kind == "dismiss" and not self.composition:
                self.submit()
                return True
            return super().ui_event(e)
        if kind == "down":
            if e.button != "left":
                return False
            self._from = self.value
            self._from_x = e.x
            self._dragged = False
            return True
        if kind == "drag" and e.button == "left":
            by = e.x - self._from_x
            if self._dragged or abs(by) >= 3.0:
                self._dragged = True
                self.begin_edit()
                fast = 10.0 if e.shift else 0.1 if e.alt else 1.0
                # (From here on: another speed does not jump.)
                self._from += by * self.step * fast
                self._from = min(max(self._from, self.min), self.max)
                self._from_x = e.x
                self.choose(float(number_text(self._from, self.digits)))
                self.text = number_text(self.value, self.digits)
            return True
        if kind == "up" or kind == "cancel":
            self.end_edit()
            return True
        if kind == "click":
            if e.button == "left" and not self._dragged:
                self.start_typing()
            return e.button == "left"
        if kind == "confirm" or (kind == "key" and e.key == "enter"):
            self.start_typing()
            return True
        if kind == "text":
            self.start_typing()
            return super().ui_event(e)
        if kind == "key" and e.key not in ("up", "down"):
            return False
        if kind == "key_up":
            self.end_edit()
            return False
        if kind == "drag_start":
            return True
        return super().ui_event(e)

    def draw(self, p: Painter) -> None:
        if self.typing:
            super().draw(p)
            return
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        p.text_box(self.shown_text, x, y, cw, ch, self.text_look(), "center", overflow="ellipsis")


class AngleField(DragNumber):
    """An angle: kept in radians (`angle`), shown and dragged in degrees."""

    def __init__(self, angle: float = 0.0, on_angle: Callable[[float], None] | None = None) -> None:
        super().__init__(math.degrees(angle), speed=1.0, digits=1, suffix="°")
        self.on_angle = on_angle

    @property
    def angle(self) -> float:
        return math.radians(self.value)

    @angle.setter
    def angle(self, angle: float) -> None:
        self.value = math.degrees(angle)

    def choose(self, value: float) -> None:
        before = self.value
        super().choose(value)
        on_angle = self.on_angle
        if on_angle is not None and self.value != before:
            on_angle(self.angle)


class VectorField(HBox):
    """Several numbers in a row, such as a place: DragNumbers, up to four of them named."""

    def __init__(
        self,
        values: list[float],
        on_change: Callable[[list[float]], None] | None = None,
        *,
        min: float = -1.0e15,
        max: float = 1.0e15,
        speed: float = 0.1,
        digits: int = 2,
    ) -> None:
        super().__init__(gap=4.0)
        self.on_change = on_change
        self.fields: list[DragNumber] = []
        for i in range(len(values)):
            name = AXES[i] if len(values) <= len(AXES) else ""
            f = DragNumber(values[i], min, max, speed, digits, prefix=name)
            f.options(grow=1.0, basis=0.0)
            self.fields.append(f)
            adopt(self.id, self.children, f)
        for f in self.fields:
            f.on_value = self._changed

    @property
    def values(self) -> list[float]:
        return [f.value for f in self.fields]

    @values.setter
    def values(self, values: list[float]) -> None:
        for i in range(len(self.fields)):
            if self.fields[i].value != values[i]:
                self.fields[i].value = values[i]

    def _changed(self, value: float) -> None:
        on_change = self.on_change
        if on_change is not None:
            on_change(self.values)
