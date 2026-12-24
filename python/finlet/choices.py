"""Things to choose from: ComboBox with a search, MenuButton and PictureButton, dates."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.bitmap import Bitmap
from finlet.control import CALL_USUAL, Control, Painter, UIEvent, VBox, setup, state_mask
from finlet.field import TextInput
from finlet.lists import ListView
from finlet.popup import Dropdown, Layer, MenuItem, open_menu
from finlet.widgets import Button, draw_arrow


class ComboSearch(TextInput):
    """The field over a ComboBox's list: what is typed there chooses among the lines."""

    def __init__(self, combo: "ComboBox", layer: Layer, rows: ListView) -> None:
        super().__init__(placeholder="…")
        self.combo = combo
        self.layer = layer
        self.list = rows
        self.found: list[int] = []  # the choice that each line is

    def changed(self) -> None:
        super().changed()
        self.look()

    def look(self) -> None:
        """Lists the choices that have the text in them."""
        wanted = self.text.lower()
        choices = self.combo.choices
        self.found = [i for i in range(len(choices)) if wanted in choices[i].lower()]
        self.list.items = [choices[i] for i in self.found]
        self.list.selected = 0 if self.found else -1
        self.list.scroll_to(0.0, 0.0)
        self.list.refresh()

    def take(self, line: int) -> None:
        combo = self.combo
        text = self.text
        i = self.found[line] if 0 <= line < len(self.found) else -1
        self.layer.close()
        if i >= 0:
            combo.typed = ""
            combo.choose(i)
        elif combo.free and text:
            combo.type_in(text)

    def submit(self) -> None:
        self.take(self.list.selected)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "key" and e.key in ("up", "down", "page_up", "page_down"):
            return self.list.ui_event(e)
        return super().ui_event(e)


class ComboBox(Dropdown):
    """A Dropdown whose list has a search field. With `free` the user may enter a text that is not
    in it: then `selected` is -1, and `value` that text."""

    def __init__(
        self,
        options: list[str],
        selected: int = -1,
        on_change: Callable[[int], None] | None = None,
        *,
        free: bool = False,
        rows: int = 10,
    ) -> None:
        super().__init__(options, selected, on_change)
        self.free = free
        self.rows = rows  # how many of the list show at once, at most
        self.typed = ""

    @property
    def value(self) -> str:
        """The text of what is chosen, or typed."""
        if self.typed:
            return self.typed
        return self.choices[self.selected] if 0 <= self.selected < len(self.choices) else ""

    def type_in(self, text: str) -> None:
        """Takes a text of the user's own."""
        self.typed = text
        self.selected = -1
        on_change = self.on_change
        if on_change is not None:
            on_change(-1)

    def open(self) -> None:
        layer = Layer()
        rows = ListView()
        search = ComboSearch(self, layer, rows)
        rows.on_select = None
        box = VBox(gap=4.0)
        box.set_type("MenuPanel")
        box.takes_mouse = True
        shown = float(max(1, min(self.rows, len(self.choices))))
        rows.options(min_height=shown * rows.row_height + 8.0)
        rows.on_pick = search.take
        box.add(search, rows)
        search.look()
        if self.selected >= 0:
            rows.selected = self.selected
        x, y, w, h = self.window_rect
        layer.inside_only = True  # (a window of its own would not get what is typed)
        layer.open(max(self.window, 0))
        layer.put(box, x, y, w, h + 2.0)
        search.grab_focus()


class MenuButton(Button):
    """A button that opens a menu."""

    def __init__(self, text: str, items: list[MenuItem]) -> None:
        super().__init__(text)
        self.items = items

    def press(self) -> None:
        super().press()
        x, y, w, h = self.window_rect
        open_menu(self.items, max(self.window, 0), x, y, 0.0, h + 2.0)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        return look.width(self.text) + look.size * 1.1 + 1.0, look.line_height

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        p.focus_ring(self, 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        look = self.text_look()
        s = look.size
        p.text_box(self.text, x, y, max(cw - s * 1.1, 0.0), ch, look, overflow="ellipsis")
        draw_arrow(p, "down", x + cw - s * 0.35, y + ch * 0.5, s * 0.3, look.color)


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
        super().__init__(text, on_press, classes="picture")
        self.bitmap = bitmap
        self.size = size

    def _picture(self) -> tuple[float, float]:
        w = float(self.bitmap.width)
        h = float(self.bitmap.height)
        if self.size > 0.0 and h > 0.0:
            return w * self.size / h, self.size
        return w, h

    def content_size(self, width: float) -> tuple[float, float]:
        w, h = self._picture()
        if self.text:
            tw, th = self.text_look().measure(self.text)
            return w + 6.0 + tw, max(h, th)
        return w, h

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        p.focus_ring(self, 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        pw, ph = self._picture()
        look = self.text_look()
        room = pw + (6.0 + look.width(self.text) if self.text else 0.0)
        x += max((cw - room) * 0.5, 0.0)
        p.bitmap(self.bitmap.id, x, y + (ch - ph) * 0.5, pw, ph, 0xFFFFFF00 | (look.color & 255))
        if self.text:
            p.text_box(self.text, x + pw + 6.0, y, max(cw - pw - 6.0, 0.0), ch, look)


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
        layer.inside_only = True  # (for the keys)
        layer.open(max(self.window, 0))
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
