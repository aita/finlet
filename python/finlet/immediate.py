"""Widgets by calls instead of objects: for tools and settings that are quick to write.

    def tools(im: ui.Immediate) -> None:
        with im.panel("Brush", 10.0, 10.0):
            state.size = im.slider("Size", state.size, 1.0, 100.0)
            if im.button("Clear"):
                state.clear()

    ui.Immediate(app.root, tools)

The function runs before each frame. A call makes its widget the first time, finds it again the
next (by its kind, its text and where it is; `id` tells two alike apart) and destroys it when it is
not called any more.
"""

from collections.abc import Callable
from typing import Self

from finlet.app import FrameCall, animate, before_frames
from finlet.bitmap import Bitmap, Picture
from finlet.choices import ComboBox, DateField, MenuButton, PictureButton
from finlet.colors import ColorField
from finlet.control import Control, Grid, HBox, Painter, Panel, Scroll, VBox, give_type
from finlet.drag import AngleField, DragNumber, VectorField
from finlet.field import SpinBox, TextInput
from finlet.fold import Collapsing, InnerWindow
from finlet.lists import ListView
from finlet.panes import TabPage, Tabs
from finlet.plot import Plot
from finlet.popup import Dropdown, MenuItem
from finlet.table import Column, Table
from finlet.widgets import (
    ArrowButton,
    Bullet,
    Button,
    Checkbox,
    Label,
    Link,
    ProgressBar,
    RangeSlider,
    Selectable,
    Separator,
    Slider,
    Spinner,
    Toggle,
    draw_choice,
)


class Slot:
    """A widget of a place in the function, and the ones called inside it."""

    def __init__(self, control: Control) -> None:
        self.control = control
        self.frame = 0
        self.slots: dict[str, Slot] = {}
        self.used = 0  # how many widgets this frame has put in it
        self.changed = False  # by the user, since the last frame
        self.picked = -1  # which line of a menu
        self.off = False  # in a `disabled`
        self.inside: Slot | None = None  # where the calls inside go, when that is a part of it


class Scope:
    """`with im.panel(...)`: what is called inside goes into it."""

    def __init__(self, im: "Immediate", slot: Slot) -> None:
        self.im = im
        self.slot = slot
        self.is_open = True  # whether what is inside shows; the calls may be left out if not

    def __enter__(self) -> Self:
        self.im.stack.append(self.slot)
        return self

    def __exit__(self, kind: object, error: object, trace: object) -> None:
        self.im.stack.pop()


class Immediate:
    """Runs a function that says what a control shows, each frame, until `stop`."""

    def __init__(self, root: Control, show: "Callable[[Immediate], None]") -> None:
        self.root = Slot(root)
        self.show = show
        self.stack: list[Slot] = []
        self.frame = 0
        self.again = False
        self.last: Control | None = None  # the widget of the last call
        self.call: FrameCall | None = None
        self.call = before_frames(self.run)

    def stop(self) -> None:
        """Ends it, and the widgets it made."""
        self._forget()
        self.frame += 1
        self._sweep(self.root)

    def run(self) -> None:
        if not self.root.control.alive:
            self._forget()
            return
        self.frame += 1
        self.again = False
        self.root.used = 0
        self.stack = [self.root]
        self.show(self)
        self._sweep(self.root)
        if self.again:  # what was said before the change is said anew
            animate()

    def _forget(self) -> None:
        call = self.call
        if call is not None:
            call.stop()
            self.call = None

    def _sweep(self, slot: Slot) -> None:
        for key in list(slot.slots):
            s = slot.slots[key]
            if s.frame != self.frame:
                c = s.control
                tabs = slot.control
                if isinstance(tabs, Tabs) and isinstance(c, TabPage) and c.alive:
                    tabs.remove_page(c)
                else:
                    c.destroy()
                slot.slots.pop(key)
            else:
                self._sweep(s)
                inside = s.inside
                if inside is not None:
                    self._sweep(inside)

    def _find(self, kind: str, text: str, id: str, make: Callable[[], Control]) -> Slot:
        at = self.stack[-1]
        key = f"{kind}\n{id if id else text}"
        first = key
        n = 1
        while key in at.slots and at.slots[key].frame == self.frame:  # a second one alike
            n += 1
            key = f"{first}\n{n}"
        old = at.slots.get(key)
        if old is not None and old.control.alive:
            found: Slot = old
            here = at.control.children
            i = self._place(at)
            if i >= len(here) or here[i] is not found.control:
                at.control.add_child(found.control, i)
        else:
            found = Slot(make())
            at.slots[key] = found
            tabs = at.control
            page = found.control
            if isinstance(tabs, Tabs) and isinstance(page, TabPage):
                tabs.add_page(page, at.used)
            else:
                at.control.add_child(found.control, self._place(at))
        found.frame = self.frame
        found.used = 0
        if found.off != at.off:
            found.off = at.off
            found.control.disabled = at.off
        at.used += 1
        self.last = found.control
        return found

    def _inside(self, s: Slot, control: Control, off: bool = False) -> Scope:
        """What is called next goes into a part of a widget."""
        inside = s.inside
        if inside is None:
            inside = Slot(control)
            s.inside = inside
        inside.used = 0
        inside.off = s.off or off
        return Scope(self, inside)

    def _place(self, at: Slot) -> int:
        """Where the next widget goes: after the ones so far, and what the program put there."""
        first = len(at.control.children) - len(at.slots) if at is self.root else 0
        return max(first, 0) + at.used

    def _touch(self, s: Slot) -> bool:
        """Whether the user changed it since the last frame."""
        changed = s.changed
        s.changed = False
        if changed:
            self.again = True
        return changed

    # ---- containers ----

    def panel(
        self, title: str = "", x: float = 10.0, y: float = 10.0, *, width: float = 0.0, id: str = ""
    ) -> Scope:
        s = self._find("panel", title, id, Panel)
        s.control.options(x=x, y=y, min_width=width, padding=10.0)
        self.stack.append(s)
        column = self._find("column", "", "", _column)
        self.stack.pop()
        scope = Scope(self, column)
        if title:
            self.stack.append(column)
            self.label(title)
            self.stack.pop()
        return scope

    def row(self, *, id: str = "") -> Scope:
        return Scope(self, self._find("row", "", id, _row))

    def column(self, *, id: str = "") -> Scope:
        return Scope(self, self._find("column", "", id, _column))

    def disabled(self, on: bool = True, *, id: str = "") -> Scope:
        """What is inside cannot be used while `on`."""
        s = self._find("disabled", "", id, _column)
        return self._inside(s, s.control, on)

    def grid(self, columns: int, *, id: str = "") -> Scope:
        """Its widgets go in cells, left to right."""
        return Scope(self, self._find(f"grid {columns}", "", id, _grid(columns)))

    def scroll(self, height: float, *, id: str = "") -> Scope:
        s = self._find("scroll", "", id, Scroll)
        s.control.options(min_height=height, max_height=height)
        self.stack.append(s)
        column = self._find("column", "", "", _inner_column)
        self.stack.pop()
        return Scope(self, column)

    def collapsing(self, text: str, *, is_open: bool = False, id: str = "") -> Scope:
        """A heading that shows and hides what is inside; one in another makes a tree."""
        s = self._find("collapsing", text, id, _collapsing(text, is_open))
        c = s.control
        if not isinstance(c, Collapsing):
            raise TypeError("not a collapsing")
        c.header.text = text
        c.on_change = _bool_marker(s)
        self._touch(s)
        scope = self._inside(s, c.body)
        scope.is_open = c.is_open
        return scope

    def window(
        self,
        title: str,
        x: float = 20.0,
        y: float = 20.0,
        *,
        width: float = 0.0,
        height: float = 0.0,
        id: str = "",
    ) -> Scope:
        """A window inside the control: the user moves, folds and resizes it."""
        s = self._find("window", title, id, _window(title, x, y, width, height))
        c = s.control
        if not isinstance(c, InnerWindow):
            raise TypeError("not a window")
        c.title = title
        scope = self._inside(s, c.body)
        scope.is_open = not c.folded
        return scope

    def tabs(self, *, id: str = "") -> Scope:
        """Around `with im.tab(...)`s."""
        return Scope(self, self._find("tabs", "", id, _tabs))

    def tab(self, title: str, *, id: str = "") -> Scope:
        tabs = self.stack[-1].control
        s = self._find("tab", title, id, _page(title))
        c = s.control
        if not isinstance(tabs, Tabs) or not isinstance(c, TabPage):
            raise TypeError("a tab goes in tabs")
        c.title = title
        tabs.on_change = _int_marker(s)
        self._touch(s)
        self.stack.append(s)
        column = self._find("column", "", "", _column)
        self.stack.pop()
        scope = Scope(self, column)
        scope.is_open = tabs.page is c
        return scope

    def _labelled(self, kind: str, text: str, id: str, make: Callable[[], Control]) -> Slot:
        row = self._find("row " + kind, text, id, _row)
        self.stack.append(row)
        self.label(text, id="label").options(min_width=80.0)
        s = self._find(kind, "", "", make)
        self.stack.pop()
        return s

    # ---- widgets ----

    def label(self, text: str, *, id: str = "") -> Label:
        s = self._find("label", "", id, Label)
        c = s.control
        if not isinstance(c, Label):
            raise TypeError("not a label")
        c.text = text
        return c

    def separator(self, text: str = "") -> None:
        s = self._find("separator", text, "", Separator)
        c = s.control
        if isinstance(c, Separator):
            c.text = text

    def bullet(self, text: str, *, id: str = "") -> None:
        s = self._find("bullet", "", id, _bullet)
        c = s.control
        if isinstance(c, Label):
            c.text = text

    def spinner(self, *, id: str = "") -> None:
        """Turns while something works."""
        self._find("spinner", "", id, Spinner)

    def picture(self, bitmap: Bitmap, *, id: str = "") -> None:
        s = self._find("picture", "", id, Picture)
        c = s.control
        if isinstance(c, Picture):
            c.bitmap = bitmap

    def tooltip(self, text: str) -> None:
        """What the widget of the last call says when the pointer rests on it."""
        last = self.last
        if last is not None:
            last.tooltip = text

    def button(self, text: str, *, id: str = "", disabled: bool = False) -> bool:
        """True in the frame after it was pressed."""
        s = self._find("button", text, id, Button)
        c = s.control
        if isinstance(c, Button):
            c.text = text
            c.disabled = disabled or s.off
            c.on_press = _marker(s)
        return self._touch(s)

    def link(self, text: str, *, url: str = "", id: str = "") -> bool:
        s = self._find("link", text, id, _link)
        c = s.control
        if isinstance(c, Link):
            c.text = text
            c.url = url
            c.on_press = _marker(s)
        return self._touch(s)

    def arrow_button(self, direction: str, *, id: str = "") -> bool:
        s = self._find("arrow", direction, id, ArrowButton)
        c = s.control
        if isinstance(c, ArrowButton):
            c.direction = direction
            c.on_press = _marker(s)
        return self._touch(s)

    def picture_button(self, bitmap: Bitmap, *, size: float = 0.0, id: str = "") -> bool:
        s = self._find("picture button", "", id, _picture_button(bitmap))
        c = s.control
        if isinstance(c, PictureButton):
            c.bitmap = bitmap
            c.size = size
            c.on_press = _marker(s)
        return self._touch(s)

    def menu(self, text: str, items: list[str], *, id: str = "") -> int:
        """A button that opens a menu: which of the items was chosen, or -1."""
        s = self._find("menu", text, id, _menu)
        c = s.control
        if isinstance(c, MenuButton):
            c.text = text
            c.items = [MenuItem(items[i], _picker(s, i)) for i in range(len(items))]
        return s.picked if self._touch(s) else -1

    def selectable(self, text: str, value: bool, *, id: str = "") -> bool:
        s = self._find("selectable", text, id, _selectable)
        c = s.control
        if isinstance(c, Selectable):
            c.text = text
            c.on_change = _bool_marker(s)
            if self._touch(s):
                return c.checked
            c.checked = value
        return value

    def checkbox(self, text: str, value: bool, *, mixed: bool = False, id: str = "") -> bool:
        s = self._find("checkbox", text, id, Checkbox)
        c = s.control
        if isinstance(c, Checkbox):
            c.text = text
            c.on_edit_end = _marker(s)
            if self._touch(s):
                return c.checked
            c.checked = value
            c.mixed = mixed
        return value

    def toggle(self, text: str, value: bool, *, id: str = "") -> bool:
        s = self._find("toggle", text, id, Toggle)
        c = s.control
        if isinstance(c, Toggle):
            c.text = text
            c.on_edit_end = _marker(s)
            if self._touch(s):
                return c.checked
            c.checked = value
        return value

    def radio(self, text: str, value: str, current: str, *, id: str = "") -> str:
        """One of several: self.mode = im.radio("Easy", "easy", self.mode)."""
        s = self._find("radio", text, id, _Choice)
        c = s.control
        if isinstance(c, _Choice):
            c.text = text
            c.on_edit_end = _marker(s)
            chosen = self._touch(s)
            c.checked = chosen or value == current
            if chosen:
                return value
        return current

    def slider(
        self,
        text: str,
        value: float,
        min: float = 0.0,
        max: float = 1.0,
        *,
        step: float = 0.0,
        logarithmic: bool = False,
        id: str = "",
    ) -> float:
        s = self._labelled("slider", text, id, _slider)
        c = s.control
        if isinstance(c, Slider):
            c.logarithmic = logarithmic and min > 0.0
            c.min = min
            c.max = max
            c.step = step
            c.on_change = _float_marker(s)
            if self._touch(s):
                return c.value
            c.value = value
        return value

    def spinbox(
        self,
        text: str,
        value: float,
        min: float = 0.0,
        max: float = 100.0,
        step: float = 1.0,
        *,
        digits: int = 0,
        id: str = "",
    ) -> float:
        s = self._labelled("spinbox", text, id, SpinBox)
        c = s.control
        if isinstance(c, SpinBox):
            c.min = min
            c.max = max
            c.step = step
            c.digits = digits
            c.on_value = _float_marker(s)
            if self._touch(s):
                return c.value
            if c.value != value:
                c.value = value
        return value

    def range_slider(
        self,
        text: str,
        low: float,
        high: float,
        min: float = 0.0,
        max: float = 1.0,
        *,
        step: float = 0.0,
        id: str = "",
    ) -> tuple[float, float]:
        s = self._labelled("range", text, id, _range)
        c = s.control
        if isinstance(c, RangeSlider):
            c.min = min
            c.max = max
            c.step = step
            c.on_change = _pair_marker(s)
            if self._touch(s):
                return c.low, c.high
            c.low = low
            c.high = high
        return low, high

    def drag(
        self,
        text: str,
        value: float,
        speed: float = 1.0,
        *,
        min: float = -1.0e15,
        max: float = 1.0e15,
        digits: int = 0,
        suffix: str = "",
        id: str = "",
    ) -> float:
        """A number to drag sideways."""
        s = self._labelled("drag", text, id, _drag)
        c = s.control
        if isinstance(c, DragNumber):
            c.min = min
            c.max = max
            c.step = speed
            c.digits = digits
            c.suffix = suffix
            c.on_value = _float_marker(s)
            if self._touch(s):
                return c.value
            if c.value != value:
                c.value = value
        return value

    def angle(self, text: str, radians: float, *, id: str = "") -> float:
        s = self._labelled("angle", text, id, _angle)
        c = s.control
        if isinstance(c, AngleField):
            c.on_angle = _float_marker(s)
            if self._touch(s):
                return c.angle
            if c.angle != radians:
                c.angle = radians
        return radians

    def vector(
        self, text: str, values: list[float], speed: float = 0.1, *, id: str = ""
    ) -> list[float]:
        s = self._labelled(f"vector {len(values)}", text, id, _vector(len(values)))
        c = s.control
        if isinstance(c, VectorField):
            for f in c.fields:
                f.step = speed
            c.on_change = _list_marker(s)
            if self._touch(s):
                return c.values
            c.values = values
        return values

    def dropdown(self, text: str, selected: int, choices: list[str], *, id: str = "") -> int:
        return self._choice(self._labelled("dropdown", text, id, _dropdown), selected, choices)

    def combo(self, text: str, selected: int, choices: list[str], *, id: str = "") -> int:
        """A dropdown with a search field."""
        return self._choice(self._labelled("combo", text, id, _combo), selected, choices)

    def _choice(self, s: Slot, selected: int, choices: list[str]) -> int:
        c = s.control
        if isinstance(c, Dropdown):
            c.choices = choices
            c.on_change = _int_marker(s)
            if self._touch(s):
                return c.selected
            c.selected = selected
        return selected

    def list_box(
        self, text: str, selected: int, items: list[str], *, rows: int = 6, id: str = ""
    ) -> int:
        """A list; `text` tells it apart, and does not show."""
        s = self._find("list", text, id, ListView)
        c = s.control
        if isinstance(c, ListView):
            c.options(min_height=float(rows) * c.row_height + 8.0)
            if c.items != items:
                c.items = items.copy()
                c.refresh()
            c.on_select = _int_marker(s)
            if self._touch(s):
                return c.selected
            if c.selected != selected:
                c.selected = selected
        return selected

    def table(
        self,
        text: str,
        titles: list[str],
        cells: list[list[str]],
        selected: int = -1,
        *,
        rows: int = 6,
        id: str = "",
    ) -> int:
        """Rows of cells under titles; which one is selected. `text` does not show."""
        s = self._find("table " + "\n".join(titles), text, id, _table(titles))
        c = s.control
        if isinstance(c, _Cells):
            c.options(min_height=float(rows) * c.row_height + c.header_height + 2.0)
            if c.cells.rows != cells:
                c.cells.rows = [r.copy() for r in cells]
                c.refresh(len(cells))
            c.on_select = _int_marker(s)
            if self._touch(s):
                return c.selected
            if c.selected != selected:
                c.selected = selected
        return selected

    def plot(
        self,
        text: str,
        ys: list[float],
        kind: str = "line",
        *,
        height: float = 120.0,
        id: str = "",
    ) -> None:
        """`kind`: "line", "points" or "bars"."""
        s = self._find("plot", text, id, _plot)
        c = s.control
        if isinstance(c, Plot):
            c.options(min_height=height)
            old = c.series[0] if c.series else None
            if old is None or old.ys != ys or old.kind != kind or old.name != text:
                c.clear_series()
                if kind == "bars":
                    c.bars(ys.copy(), name=text)
                elif kind == "points":
                    c.points(ys.copy(), name=text)
                else:
                    c.line(ys.copy(), name=text)

    def color(self, text: str, color: int, *, id: str = "") -> int:
        """0xRRGGBBAA."""
        s = self._labelled("color", text, id, ColorField)
        c = s.control
        if isinstance(c, ColorField):
            c.on_change = _int_marker(s)
            if self._touch(s):
                return c.color
            c.color = color
        return color

    def date(self, text: str, date: tuple[int, int, int], *, id: str = "") -> tuple[int, int, int]:
        s = self._labelled("date", text, id, _date)
        c = s.control
        if isinstance(c, DateField):
            c.on_change = _date_marker(s)
            if self._touch(s):
                return c.date
            c.date = date
        return date

    def text_input(
        self,
        text: str,
        value: str,
        *,
        placeholder: str = "",
        password: bool = False,
        rows: int = 1,
        id: str = "",
    ) -> str:
        """With more than one row, a text of several lines."""
        make = _secret if password else _lines(rows) if rows > 1 else _text
        kind = "secret" if password else f"text {rows}" if rows > 1 else "text"
        s = self._labelled(kind, text, id, make)
        c = s.control
        if isinstance(c, TextInput):
            c.placeholder = placeholder
            c.on_change = _str_marker(s)
            if self._touch(s):
                return c.text
            c.text = value
        return value

    def progress(
        self, fraction: float = 0.0, *, text: str = "", busy: bool = False, id: str = ""
    ) -> None:
        """How far something is, or only that it goes on (`busy`)."""
        s = (
            self._labelled("progress", text, id, _progress)
            if text
            else self._find("progress", "", id, ProgressBar)
        )
        c = s.control
        if isinstance(c, ProgressBar):
            c.value = fraction
            c.busy = busy


class _Choice(Checkbox):
    """A radio button without a group: the calls keep the choice."""

    def __init__(self) -> None:
        super().__init__()
        give_type(self.id, "RadioButton")

    def draw_mark(self, p: Painter, x: float, y: float, box: float) -> None:
        draw_choice(self, p, x, y, box, self.checked)


class _Rows:
    """The texts of a table."""

    def __init__(self) -> None:
        self.rows: list[list[str]] = []


class _Cells(Table):
    def __init__(self, titles: list[str], cells: _Rows) -> None:
        columns: list[Column] = []
        for i in range(len(titles)):
            columns.append(Column(titles[i], _cell(cells, i), 60.0, grow=1.0))
        super().__init__(columns)
        self.cells = cells


def _cell(cells: _Rows, column: int) -> Callable[[int], str]:
    def text(row: int) -> str:
        r = cells.rows[row]
        return r[column] if column < len(r) else ""

    return text


def _table(titles: list[str]) -> Callable[[], Control]:
    return lambda: _Cells(titles, _Rows())


def _grid(columns: int) -> Callable[[], Control]:
    return lambda: Grid(columns, gap=6.0)


def _collapsing(text: str, is_open: bool) -> Callable[[], Control]:
    return lambda: Collapsing(text, is_open=is_open)


def _window(title: str, x: float, y: float, w: float, h: float) -> Callable[[], Control]:
    return lambda: InnerWindow(title, x=x, y=y, width=w, height=h)


def _tabs() -> Control:
    return Tabs()


def _page(title: str) -> Callable[[], Control]:
    return lambda: TabPage(title)


def _picture_button(bitmap: Bitmap) -> Callable[[], Control]:
    return lambda: PictureButton(bitmap)


def _vector(count: int) -> Callable[[], Control]:
    return lambda: VectorField([0.0 for i in range(count)]).options(grow=1.0)


def _lines(rows: int) -> Callable[[], Control]:
    def make() -> Control:
        field = TextInput(multiline=True)
        field.rows = rows
        return field.options(grow=1.0)

    return make


def _secret() -> Control:
    return TextInput(password=True).options(grow=1.0)


def _inner_column() -> Control:
    return VBox(gap=6.0)


def _bullet() -> Control:
    return Bullet("")


def _link() -> Control:
    return Link("")


def _menu() -> Control:
    return MenuButton("", [])


def _selectable() -> Control:
    return Selectable("")


def _range() -> Control:
    return RangeSlider().options(grow=1.0, min_width=120.0)


def _drag() -> Control:
    return DragNumber().options(grow=1.0)


def _angle() -> Control:
    return AngleField().options(grow=1.0)


def _dropdown() -> Control:
    return Dropdown([]).options(grow=1.0)


def _combo() -> Control:
    return ComboBox([]).options(grow=1.0)


def _date() -> Control:
    return DateField((2000, 1, 1)).options(grow=1.0)


def _plot() -> Control:
    return Plot()


def _row() -> Control:
    return HBox(gap=6.0, align="center")


def _column() -> Control:
    return VBox(gap=6.0).options(anchor="full")


def _slider() -> Control:
    return Slider().options(grow=1.0, min_width=120.0)


def _text() -> Control:
    return TextInput().options(grow=1.0)


def _progress() -> Control:
    return ProgressBar().options(grow=1.0)


def _marker(s: Slot) -> Callable[[], None]:
    def mark() -> None:
        s.changed = True

    return mark


def _float_marker(s: Slot) -> Callable[[float], None]:
    def mark(value: float) -> None:
        s.changed = True

    return mark


def _str_marker(s: Slot) -> Callable[[str], None]:
    def mark(value: str) -> None:
        s.changed = True

    return mark


def _bool_marker(s: Slot) -> Callable[[bool], None]:
    def mark(value: bool) -> None:
        s.changed = True

    return mark


def _int_marker(s: Slot) -> Callable[[int], None]:
    def mark(value: int) -> None:
        s.changed = True

    return mark


def _list_marker(s: Slot) -> Callable[[list[float]], None]:
    def mark(value: list[float]) -> None:
        s.changed = True

    return mark


def _date_marker(s: Slot) -> Callable[[tuple[int, int, int]], None]:
    def mark(value: tuple[int, int, int]) -> None:
        s.changed = True

    return mark


def _pair_marker(s: Slot) -> Callable[[float, float], None]:
    def mark(low: float, high: float) -> None:
        s.changed = True

    return mark


def _picker(s: Slot, i: int) -> Callable[[], None]:
    def pick() -> None:
        s.picked = i
        s.changed = True

    return pick
