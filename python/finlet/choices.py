"""PictureButton, and dates to choose from."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.bitmap import Bitmap, give_bitmap
from finlet.control import (
    CALL_USUAL,
    Control,
    Painter,
    UIEvent,
    get_number,
    no_calls,
    put_number,
    setup,
    state_mask,
)
from finlet.popup import Layer
from finlet.widgets import Button, draw_arrow


class PictureButton(Button):
    """A button with a picture, and a text beside it if there is one. A size of 0 is the
    picture's own."""

    def __init__(
        self,
        bitmap: Bitmap,
        on_press: Callable[[], None] | None = None,
        *,
        text: str = "",
        size: float = 0.0,
    ) -> None:
        super().__init__(text, on_press, classes="picture", kind="PictureButton")
        self._bitmap = bitmap
        give_bitmap(self.id, bitmap)
        put_number(self.id, "size", size)
        if type(self) is PictureButton:
            no_calls(self.id)

    @property
    def bitmap(self) -> Bitmap:
        return self._bitmap

    @bitmap.setter
    def bitmap(self, bitmap: Bitmap) -> None:
        if bitmap is not self._bitmap:
            self._bitmap = bitmap
            give_bitmap(self.id, bitmap)

    @property
    def size(self) -> float:
        return get_number(self.id, "size")

    @size.setter
    def size(self, value: float) -> None:
        put_number(self.id, "size", value)


# ---- dates ----

MONTHS: Final = (
    "January", "February", "March", "April", "May", "June", "July", "August", "September",
    "October", "November", "December",
)  # fmt: skip
DAYS: Final = ("Mo", "Tu", "We", "Th", "Fr", "Sa", "Su")
CELL: Final = 28.0


def days_of(year: int, month: int) -> int:
    """How many days a month has."""
    if month == 2:
        return 29 if year % 4 == 0 and (year % 100 != 0 or year % 400 == 0) else 28
    return 30 if month in (4, 6, 9, 11) else 31


def weekday_of(year: int, month: int, day: int) -> int:
    """0 is a Monday."""
    y = year - 1 if month < 3 else year
    m = month + 12 if month < 3 else month
    return (day + 13 * (m + 1) // 5 + y + y // 4 - y // 100 + y // 400 + 5) % 7


class Calendar(Control):
    """A month to choose a day from. `date` is the year, the month and the day. The arrows move by
    days and weeks, Page Up and Page Down by months."""

    def __init__(
        self,
        date: tuple[int, int, int],
        on_change: Callable[[tuple[int, int, int]], None] | None = None,
        *,
        sunday_first: bool = False,
    ) -> None:
        super().__init__(type_name="Calendar", calls=CALL_USUAL)
        self._date = date
        self.on_change = on_change
        self.sunday_first = sunday_first
        self.year = date[0]  # what shows
        self.month = date[1]
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    @property
    def date(self) -> tuple[int, int, int]:
        return self._date

    @date.setter
    def date(self, date: tuple[int, int, int]) -> None:
        """The program's: `on_change` does not hear it."""
        self._date = date
        self.year = date[0]
        self.month = date[1]

    def choose(self, date: tuple[int, int, int]) -> None:
        """As the user does it."""
        if date != self._date:
            self.date = date
            on_change = self.on_change
            if on_change is not None:
                on_change(date)

    def turn(self, months: int) -> None:
        """Shows another month."""
        at = self.year * 12 + self.month - 1 + months
        if 12 <= at < 120000:
            self.year = at // 12
            self.month = at % 12 + 1

    def _first(self) -> int:
        """The column of the month's first day."""
        n = weekday_of(self.year, self.month, 1)
        return (n + 1) % 7 if self.sunday_first else n

    def content_size(self, width: float) -> tuple[float, float]:
        return 7.0 * CELL, 8.0 * CELL

    def step_days(self, by: int) -> None:
        y, m, d = self._date
        d += by
        while d < 1:
            y, m = (y - 1, 12) if m == 1 else (y, m - 1)
            d += days_of(y, m)
        while d > days_of(y, m):
            d -= days_of(y, m)
            y, m = (y + 1, 1) if m == 12 else (y, m + 1)
        if 1 <= y < 10000:
            self.choose((y, m, d))

    def step_months(self, by: int) -> None:
        y, m, d = self._date
        at = y * 12 + m - 1 + by
        if 12 <= at < 120000:
            y = at // 12
            m = at % 12 + 1
            self.choose((y, m, min(d, days_of(y, m))))

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if e.kind == "click" and e.button == "left":
            x0, y0, w, h = self.content_rect
            column = int(math.floor((e.x - x0) / CELL))
            line = int(math.floor((e.y - y0) / CELL))
            if line == 0:
                if column <= 0:
                    self.turn(-1)
                elif column >= 6:
                    self.turn(1)
                return True
            day = (line - 2) * 7 + column - self._first() + 1
            if line >= 2 and 0 <= column < 7 and 1 <= day <= days_of(self.year, self.month):
                self.choose((self.year, self.month, day))
                self.picked()
            return True
        if e.kind == "wheel":
            self.turn(-1 if e.delta_y > 0.0 else 1)
            return True
        if e.kind == "confirm":
            self.picked()
            return True
        if e.kind == "key":
            steps = {"left": -1, "right": 1, "up": -7, "down": 7}
            by = steps.get(e.key, 0)
            if by != 0:
                self.step_days(by)
                return True
            if e.key == "page_up" or e.key == "page_down":
                self.step_months(1 if e.key == "page_down" else -1)
                return True
        return False

    def picked(self) -> None:
        """The user is done with it."""

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x0, y0, w, h = self.content_rect
        look = self.text_look()
        dim = self.text_look("weekday")
        title = f"{MONTHS[self.month - 1]} {self.year}"
        p.text_box(title, x0 + CELL, y0, 5.0 * CELL, CELL, look, "center")
        draw_arrow(p, "left", x0 + CELL * 0.5, y0 + CELL * 0.5, 5.0, look.color)
        draw_arrow(p, "right", x0 + CELL * 6.5, y0 + CELL * 0.5, 5.0, look.color)
        for i in range(7):
            name = DAYS[(i + 6) % 7 if self.sunday_first else i]
            p.text_box(name, x0 + float(i) * CELL, y0 + CELL, CELL, CELL, dim, "center")
        at = self._first()
        chosen = state_mask("selected")
        for day in range(1, days_of(self.year, self.month) + 1):
            x = x0 + float(at % 7) * CELL
            y = y0 + float(at // 7 + 2) * CELL
            states = chosen if (self.year, self.month, day) == self._date else 0
            p.box(self, "day", x + 1.0, y + 1.0, CELL - 2.0, CELL - 2.0, states)
            text = str(day)
            p.text_box(text, x, y, CELL, CELL, self.text_look("day", states), "center")
            at += 1


class _DateList(Calendar):
    """The Calendar that a DateField opens: choosing closes it."""

    def __init__(self, field: "DateField", layer: Layer) -> None:
        super().__init__(field.date, None)
        self.field = field
        self.layer = layer

    def picked(self) -> None:
        field = self.field
        date = self.date
        self.layer.close()
        field.choose(date)


class DateField(Control):
    """A date, that a Calendar opens for."""

    def __init__(
        self,
        date: tuple[int, int, int],
        on_change: Callable[[tuple[int, int, int]], None] | None = None,
    ) -> None:
        super().__init__(type_name="Dropdown")
        self.date = date
        self.on_change = on_change
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    @property
    def text(self) -> str:
        y, m, d = self.date
        return f"{y:04d}-{m:02d}-{d:02d}"

    def choose(self, date: tuple[int, int, int]) -> None:
        """As the user does it."""
        if date != self.date:
            self.date = date
            on_change = self.on_change
            if on_change is not None:
                on_change(date)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        return look.width("0000-00-00") + look.size * 1.5, look.line_height

    def open(self) -> None:
        layer = Layer()
        days = _DateList(self, layer)
        x, y, w, h = self.window_rect
        layer.open(max(self.window, 0), inside_only=True)  # (for the keys)
        layer.put(days, x, y, 0.0, h + 2.0)
        days.grab_focus()

    def ui_event(self, e: UIEvent) -> bool:
        if (e.kind == "down" and e.button == "left") or e.kind == "confirm":
            self.open()
            return True
        return e.kind == "click" or e.kind == "up"

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        s = look.size
        p.text_box(self.text, x, y, max(w - s * 1.2, 0.0), h, look, overflow="ellipsis")
        c = self.style_color("background", look.color, "marker")
        draw_arrow(p, "down", x + w - s * 0.4, y + h * 0.5, s * 0.3, c)
