"""Table: rows with columns that the user resizes, moves, hides and sorts by."""

from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.control import (
    CALL_ARRANGE,
    CALL_USUAL,
    CUSTOM,
    Control,
    Painter,
    Scroll,
    TextLook,
    UIEvent,
    adopt,
    give_type,
    setup,
)
from finlet.field import TextInput
from finlet.lists import ListView
from finlet.popup import MenuItem, popup_menu
from finlet.widgets import LINE, draw_arrow

GRAB: Final = 4.0  # how near its edge a column is resized


class Column:
    """A column of a Table: its title, and the text of each row in it.

    `key` gives a number to sort by; without one the text sorts. `grow` shares the room that is
    left. `on_edit` lets the user change the text (a double click), and gets the row and the new
    one. `paint` draws a cell in the program's own way.
    """

    def __init__(
        self,
        title: str,
        text: Callable[[int], str],
        width: float = 120.0,
        *,
        align: str = "left",
        grow: float = 0.0,
        key: Callable[[int], float] | None = None,
        sortable: bool = True,
        on_edit: Callable[[int, str], None] | None = None,
        paint: Callable[[Painter, int, float, float, float, float, TextLook], None] | None = None,
    ) -> None:
        self.title = title
        self.text = text
        self.width = width
        self.align = align
        self.grow = grow
        self.key = key
        self.sortable = sortable
        self.on_edit = on_edit
        self.paint = paint
        self.visible = True


class ColumnGrip(Control):
    """The edge of a column, to resize it."""

    def __init__(self, header: "TableHeader", column: Column) -> None:
        super().__init__(type_name="ColumnGrip")
        self.header = header
        self.column = column
        self._grab = 0.0
        setup(self.id, lib.FIN_CURSOR, 8.0)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self._grab = e.x
            return True
        if e.kind == "drag" and e.button == "left":
            self.header.table.resize_column(self.column, e.x - self._grab)
            return True
        return e.kind in ("up", "drag_start", "click")


class TableHeader(Control):
    """The titles of a Table. A click sorts, a drag moves the column, and the right button has a
    menu of what is shown."""

    def __init__(self) -> None:
        super().__init__(type_name="TableHeader", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.of: Table | None = None
        self.grips: list[ColumnGrip] = []
        self._from = -1  # the column that is dragged, and before which one it would go
        self._to = -1

    @property
    def table(self) -> "Table":
        t = self.of
        if t is None:
            raise RuntimeError("a part of a table without one")
        return t

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        places = self.table.places()
        for g in self.grips:
            at = -100.0
            for c, cx, cw in places:
                if c is g.column:
                    at = cx + cw - GRAB
            g.place_at(at, y, 2.0 * GRAB, height)

    def ui_event(self, e: UIEvent) -> bool:
        table = self.table
        if e.target is not self:
            return False
        if e.kind == "down":
            self._from = table.place_at_x(e.x) if e.button == "left" else -1
            self._to = -1
            return True
        if e.kind == "drag" and self._from >= 0:
            if abs(e.x - e.start_x) > 6.0 or self._to >= 0:
                places = table.places()
                self._to = len(places)
                for i in range(len(places) - 1, -1, -1):
                    if e.x < places[i][1] + places[i][2] * 0.5:
                        self._to = i
            return True
        if e.kind == "up" or e.kind == "cancel":
            a = self._from
            b = self._to
            self._to = -1
            if e.kind == "up" and a >= 0 and b >= 0:
                table.move_column(a, b)
                self._from = -1  # (its click does not sort)
            return True
        if e.kind == "click":
            if e.button == "right":
                table.open_menu(e.x, e.y)
            elif self._from >= 0:
                table.sort_by(table.places()[self._from][0])
            return True
        return e.kind == "drag_start"

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        look = self.text_look()
        line = self.style_color("border_color")
        table = self.table
        places = table.places()
        for i in range(len(places)):
            c, x, cw = places[i]
            sorted_by = c is table.sort_column
            room = max(cw - 12.0 - (14.0 if sorted_by else 0.0), 0.0)
            p.text_box(c.title, x + 6.0, 0.0, room, h, look, c.align, overflow="ellipsis")
            if sorted_by:
                way = "down" if table.descending else "up"
                draw_arrow(p, way, x + cw - 11.0, h * 0.5, 4.0, look.color)
            if x + cw < w - 1.0:  # (none along the table's own edge)
                p.rect(x + cw - LINE, 0.0, LINE, h, line)
            if self._to == i:
                p.rect(x, 0.0, 2.0, h, look.color)
        if places and self._to == len(places):
            p.rect(places[-1][1] + places[-1][2] - 2.0, 0.0, 2.0, h, look.color)
        p.rect(0.0, h - LINE, w, LINE, line)


class CellInput(TextInput):
    """What a cell's text is changed in."""

    def __init__(self, table: "Table", row: int, column: Column) -> None:
        super().__init__(column.text(row))
        self.table = table
        self.row = row
        self.column = column
        self._done = False
        self.set_padding(5.0, 0.0, 5.0, 0.0)

    def finish(self, keep: bool) -> None:
        if self._done:
            return
        self._done = True
        text = self.text
        on_edit = self.column.on_edit
        table = self.table
        table.editor = None
        self.destroy()
        if keep and on_edit is not None and text != self.column.text(self.row):
            on_edit(self.row, text)
            table.refresh()

    def give_up(self) -> None:
        """Leaves the cell as it was."""
        self._done = True
        self.table.rows.grab_focus()
        self._done = False
        self.finish(False)

    def submitted(self) -> None:
        self.table.rows.grab_focus()  # (its `blur` finishes it)
        self.finish(True)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "blur":
            super().ui_event(e)
            self.finish(True)
            return True
        if e.kind == "dismiss" and not self.composition:
            self.give_up()
            return True
        return super().ui_event(e)


class TableRows(ListView):
    """The rows of a Table."""

    def __init__(self, row_height: float) -> None:
        super().__init__(row_height=row_height)
        self.of: Table | None = None
        give_type(self.id, "TableRows")

    @property
    def table(self) -> "Table":
        t = self.of
        if t is None:
            raise RuntimeError("a part of a table without one")
        return t

    def count(self) -> int:
        t = self.of
        return len(t.order) if t is not None else 0

    def rows_event(self, e: UIEvent) -> bool:
        table = self.table
        i = int(e.y // self.row_height) if e.y >= 0.0 else -1
        if e.kind == "click" and e.button == "left" and e.clicks == 2 and 0 <= i < self.count():
            at = table.place_at_x(e.x)
            if at >= 0 and table.places()[at][0].on_edit is not None:
                table.edit(table.order[i], table.places()[at][0])
                return True
        return super().rows_event(e)

    def draw_row(
        self, p: Painter, i: int, x: float, y: float, width: float, height: float, states: int
    ) -> None:
        look = self.rows.text_look("", states)
        row = self.table.order[i]
        for c, cx, cw in self.table.places():
            paint = c.paint
            if paint is not None:
                p.clip(cx, y, cw, height)
                paint(p, row, cx, y, cw, height, look)
                p.unclip()
            else:
                room = max(cw - 12.0, 0.0)
                p.text_box(
                    c.text(row), cx + 6.0, y, room, height, look, c.align, overflow="ellipsis"
                )


class TableBody(Control):
    """The titles over the rows, as wide as the columns are together."""

    def __init__(self) -> None:
        super().__init__(layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.of: Table | None = None

    @property
    def table(self) -> "Table":
        t = self.of
        if t is None:
            raise RuntimeError("a part of a table without one")
        return t

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.table
        w = 0.0
        for c in t.columns:
            if c.visible:
                w += c.width
        return w, t.header_height + t.row_height * 3.0

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        t = self.table
        t.body_width = width
        top = t.header_height
        t.header.place_at(x, y, width, top)
        t.rows.place_at(x, y + top, width, max(height - top, 0.0))

    def draw(self, p: Painter) -> None:
        pass


class Table(Scroll):
    """Rows of text in columns; only what shows is drawn, so there may be very many.

    The program knows a row by its number, whatever the order on the screen: `selected`,
    `on_select` and `on_activate` have that. `on_sort` sorts in the program's own way instead.
    Call `refresh` when the rows change, with their number if that did.
    """

    def __init__(
        self,
        columns: list[Column],
        rows: int = 0,
        *,
        on_select: Callable[[int], None] | None = None,
        on_activate: Callable[[int], None] | None = None,
        on_sort: Callable[[Column, bool], None] | None = None,
        multiple: bool = False,
        row_height: float = 24.0,
    ) -> None:
        super().__init__(horizontal=True, vertical=False)
        self.columns = columns
        self.row_count = rows
        self.order = list(range(rows))  # the row in each line
        self.sort_column: Column | None = None
        self.descending = False
        self.on_select = on_select
        self.on_activate = on_activate
        self.on_sort = on_sort
        self.row_height = row_height
        self.header_height = 26.0
        self.body_width = 0.0
        self.editor: CellInput | None = None
        self.header = TableHeader()
        rows_view = TableRows(row_height)
        rows_view.multiple = multiple
        self.rows = rows_view
        for c in columns:
            grip = ColumnGrip(self.header, c)
            self.header.grips.append(grip)
            self.header.add_child(grip)
        self.body = TableBody()
        self.header.of = self
        rows_view.of = self
        self.body.of = self
        rows_view.on_select = self._selected
        rows_view.on_activate = self._activated
        self.body.add_child(self.header)
        self.body.add_child(self.rows)
        give_type(self.id, "Table")
        adopt(self.id, self.children, self.body)

    # ---- the columns ----

    def places(self) -> list[tuple[Column, float, float]]:
        """The columns that show, from the left: each with its x and width."""
        used = 0.0
        grow = 0.0
        for c in self.columns:
            if c.visible:
                used += c.width
                grow += c.grow
        spare = max(self.body_width - used, 0.0)
        out: list[tuple[Column, float, float]] = []
        x = 0.0
        for c in self.columns:
            if c.visible:
                w = c.width + (spare * c.grow / grow if grow > 0.0 else 0.0)
                out.append((c, x, w))
                x += w
        return out

    def place_at_x(self, x: float) -> int:
        """Which of `places` that is in; -1: none."""
        places = self.places()
        for i in range(len(places)):
            if places[i][1] <= x < places[i][1] + places[i][2]:
                return i
        return -1

    def resize_column(self, column: Column, by: float) -> None:
        for c, _, w in self.places():
            if c is column:
                c.width = max(w + by, 24.0)
                c.grow = 0.0
        self.body.mark_layout()
        self._place_editor()

    def move_column(self, a: int, b: int) -> None:
        """Moves a column that shows before the one at place b (their number: to the end)."""
        shown = [c for c in self.columns if c.visible]
        column = shown[a]
        before = shown[b] if b < len(shown) else None
        if before is column:
            return
        self.columns.remove(column)
        at = self.columns.index(before) if before is not None else len(self.columns)
        self.columns.insert(at, column)
        self.header.mark_layout()
        self._place_editor()

    def show_column(self, column: Column, on: bool) -> None:
        editor = self.editor
        if editor is not None and editor.column is column and not on:
            editor.submit()
        column.visible = on
        self.body.mark_layout()
        self._place_editor()

    def open_menu(self, x: float = 0.0, y: float = 0.0) -> None:
        """The menu of the columns, at a point of the titles."""
        last = len([c for c in self.columns if c.visible]) == 1
        items: list[MenuItem] = []
        for c in self.columns:
            enabled = not (last and c.visible)
            items.append(MenuItem(c.title, _switch(self, c), checked=c.visible, enabled=enabled))
        popup_menu(items, self.header, x, y)

    # ---- the rows ----

    def refresh(self, rows: int = -1) -> None:
        """The rows changed; `rows`: there are so many now. A cell that the user is changing stays
        with its row, and is given up if there are fewer rows, as it may be another's now."""
        editor = self.editor
        if editor is not None and 0 <= rows < self.row_count:
            editor.give_up()
        if rows >= 0:
            self.row_count = rows
        self._arrange_rows()

    def sort_by(self, column: Column | None, descending: bool | None = None) -> None:
        """Sorts by a column; by the same one again, the other way round. None: as they come."""
        if column is not None and not column.sortable:
            return
        if descending is not None:
            self.descending = descending
        else:
            self.descending = column is self.sort_column and not self.descending
        self.sort_column = column
        on_sort = self.on_sort
        if on_sort is not None and column is not None:
            on_sort(column, self.descending)
        self._arrange_rows()

    def _arrange_rows(self) -> None:
        chosen = self.selection
        current = self.rows.current
        at = self.order[current] if 0 <= current < len(self.order) else -1
        order = list(range(self.row_count))
        column = self.sort_column
        if column is not None and self.on_sort is None:
            key = column.key
            if key is not None:
                numbers = [(key(i), i) for i in order]
                numbers.sort()
                order = [i for k, i in numbers]
            else:
                text = column.text
                names = [(text(i).lower(), i) for i in order]
                names.sort()
                order = [i for n, i in names]
            if self.descending:
                order.reverse()
        self.order = order
        self.rows.current = -1
        lines: set[int] = set()
        for line in range(len(order)):
            if order[line] in chosen:
                lines.add(line)
            if order[line] == at:
                self.rows.current = line
        self.rows.selection = lines
        self.rows.refresh()
        self._place_editor()

    @property
    def selection(self) -> set[int]:
        """The rows that are chosen."""
        n = len(self.order)
        return {self.order[i] for i in sorted(self.rows.selection) if i < n}

    @property
    def selected(self) -> int:
        """The first of them on the screen; -1: none."""
        i = self.rows.selected
        return self.order[i] if 0 <= i < len(self.order) else -1

    @selected.setter
    def selected(self, row: int) -> None:
        """The program's: `on_select` does not hear it."""
        self.rows.selected = self.order.index(row) if row in self.order else -1

    def reveal_row(self, row: int) -> None:
        if row in self.order:
            self.rows.reveal_row(self.order.index(row))

    def _selected(self, line: int) -> None:
        on_select = self.on_select
        if on_select is not None:
            on_select(self.order[line])

    def _activated(self, line: int) -> None:
        on_activate = self.on_activate
        if on_activate is not None:
            on_activate(self.order[line])

    def edit(self, row: int, column: Column) -> None:
        """Lets the user change a cell, as a double click does."""
        old = self.editor
        if old is not None:
            old.finish(True)
        if row not in self.order or not column.visible:
            return
        self.rows.reveal_row(self.order.index(row))
        field = CellInput(self, row, column)
        self.editor = field
        self._place_editor()
        self.rows.rows.add_child(field)
        field.grab_focus()
        field.select_all()

    def _place_editor(self) -> None:
        """Puts the field over its cell, wherever that is now."""
        field = self.editor
        if field is None or field.row not in self.order:
            return
        y = float(self.order.index(field.row)) * self.row_height
        for c, x, w in self.places():
            if c is field.column:
                field.options(x=x, y=y, width=w, height=self.row_height)


def _switch(table: Table, column: Column) -> Callable[[], None]:
    def run() -> None:
        table.show_column(column, not column.visible)

    return run
