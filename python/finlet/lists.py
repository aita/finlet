"""Rows, of which only the ones in view are drawn: ListView and TreeView. Finlet's own in C++."""

from collections.abc import Callable
from typing import Any

from _finlet import ffi, lib

from finlet.control import (
    Control,
    RowsControl,
    controls,
    get_flag,
    get_number,
    no_calls,
    put_number,
)


class ListView(RowsControl):
    """Rows of text to choose from. For more than text, override `count` and `draw_row`.

    `on_select` hears that the choice changed; `on_activate` a double click or Enter, on a row.
    With `on_move` the user may drag a row to another place: it gets where from and where to.

    With `wrap` a row is as high as it needs: a text goes on in more lines, and a view of its own
    tells by `height_of`. `follow` keeps the end in view when rows come there, as in a log.
    """

    def __init__(
        self,
        items: list[str] | None = None,
        *,
        on_select: Callable[[int], None] | None = None,
        on_activate: Callable[[int], None] | None = None,
        on_move: Callable[[int, int], None] | None = None,
        multiple: bool = False,
        row_height: float = 24.0,
        wrap: bool = False,
        follow: bool = False,
        kind: str = "ListView",
    ) -> None:
        super().__init__(kind=kind)
        self._items: list[str] = items if items is not None else []
        self.on_select = on_select
        self.on_activate = on_activate
        self._on_move = on_move
        self._on_pick: Callable[[int], None] | None = None
        self.clicked_x = -1.0
        """In `on_activate`, by a double click: where in the row it was; else below 0."""
        self.rows = Control(given=lib.fin_list_rows(self.id))
        """What the rows are drawn on: `rows.text_look("", states)` in a `draw_row`."""
        self.children.append(self.rows)
        controls[self.rows.id] = self.rows
        put_number(self.id, "row_height", row_height)
        put_number(self.id, "multiple", 1.0 if multiple else 0.0)
        put_number(self.id, "wrap", 1.0 if wrap else 0.0)
        if follow:
            put_number(self.id, "follow", 1.0)
        self._allow()
        self._send(0)
        if type(self) is ListView:
            no_calls(self.id)
        elif kind == "ListView":
            lib.fin_list_by_program(self.id, 1)

    def _allow(self) -> None:
        lib.fin_list_allow(
            self.id,
            1 if self._on_move is not None else 0,
            1 if self._on_pick is not None else 0,
        )

    def _send(self, first: int) -> None:
        lib.fin_list_cut(self.id, first)
        for i in range(first, len(self._items)):
            lib.fin_list_add(self.id, self._items[i].encode())

    @property
    def items(self) -> list[str]:
        """Call `refresh` after a change in it; not after giving it another list."""
        return self._items

    @items.setter
    def items(self, value: list[str]) -> None:
        self._items = value
        self.refresh()

    @property
    def on_move(self) -> Callable[[int, int], None] | None:
        return self._on_move

    @on_move.setter
    def on_move(self, value: Callable[[int, int], None] | None) -> None:
        self._on_move = value
        self._allow()

    @property
    def on_pick(self) -> Callable[[int], None] | None:
        """A click on a row, chosen or not. With it, none is activated by a double click."""
        return self._on_pick

    @on_pick.setter
    def on_pick(self, value: Callable[[int], None] | None) -> None:
        self._on_pick = value
        self._allow()

    @property
    def multiple(self) -> bool:
        return get_flag(self.id, "multiple")

    @multiple.setter
    def multiple(self, value: bool) -> None:
        put_number(self.id, "multiple", 1.0 if value else 0.0)

    @property
    def row_height(self) -> float:
        """With `wrap`: of a row with one line."""
        return get_number(self.id, "row_height")

    @row_height.setter
    def row_height(self, value: float) -> None:
        put_number(self.id, "row_height", value)

    @property
    def wrap(self) -> bool:
        return get_flag(self.id, "wrap")

    @wrap.setter
    def wrap(self, value: bool) -> None:
        put_number(self.id, "wrap", 1.0 if value else 0.0)

    @property
    def follow(self) -> bool:
        return get_flag(self.id, "follow")

    @follow.setter
    def follow(self, value: bool) -> None:
        put_number(self.id, "follow", 1.0 if value else 0.0)

    # ---- for a view of something else to override: these, `row_width` and `height_of` ----

    def count(self) -> int:
        return len(self._items)

    # ---- the choice ----

    def refresh(self, first: int = 0) -> None:
        """The rows changed, from `first` on: say so for many rows with others at their end."""
        controls[self.id] = self  # (it may be asked for its rows)
        self._send(first)
        lib.fin_list_changed(self.id, first)

    @property
    def selection(self) -> set[int]:
        """The rows that are chosen. The program may give others: `on_select` does not hear it."""
        out: set[int] = set()
        i: int = lib.fin_list_chosen(self.id, 0)
        while i >= 0:
            out.add(i)
            i = lib.fin_list_chosen(self.id, len(out))
        return out

    @selection.setter
    def selection(self, value: set[int]) -> None:
        self._choose(sorted(value), self.current)

    @property
    def current(self) -> int:
        """The row that the keys go on from; -1: none."""
        i: int = lib.fin_list_current(self.id)
        return i

    @current.setter
    def current(self, i: int) -> None:
        self._choose(sorted(self.selection), i)

    def _choose(self, rows: list[int], current: int) -> None:
        controls[self.id] = self
        lib.fin_list_set_chosen(self.id, ffi.new("int[]", rows), len(rows), current)

    @property
    def selected(self) -> int:
        """The row that is chosen; -1: none."""
        i: int = lib.fin_list_chosen(self.id, 0)
        return i

    @selected.setter
    def selected(self, i: int) -> None:
        """The program's: `on_select` does not hear it."""
        rows = [i] if i >= 0 else []
        self._choose(rows, i)

    def choose(self, i: int, keep: bool = False, extend: bool = False) -> None:
        """As the user does it: `keep` the others (Ctrl), or `extend` to it (Shift)."""
        controls[self.id] = self
        lib.fin_list_choose(self.id, i, 1 if keep else 0, 1 if extend else 0)

    def step(self, key: str) -> bool:
        """As the key does: "up", "down", "page_up", "page_down", "home", "end"."""
        return self.act(key, 0.0)

    def reveal_row(self, i: int) -> None:
        lib.fin_list_reveal(self.id, i)

    def row_at(self, y: float) -> int:
        """The row at a height in `rows`: -1 above the first, `count()` or more under the last."""
        i: int = lib.fin_list_row_at(self.id, y)
        return i

    def row_top(self, i: int) -> float:
        """Where a row begins in `rows`. (With `wrap`: as of the last layout.)"""
        y: float = lib.fin_list_row_top(self.id, i)
        return y

    def activate(self, i: int) -> None:
        self.act("activate", float(i))

    def activated(self, i: int) -> None:
        """The user did it. Override it to do something else first."""
        on_activate = self.on_activate
        if on_activate is not None:
            on_activate(i)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        i = int(a)
        if what == lib.FIN_TOLD_CHANGE:
            on_select = self.on_select
            if on_select is not None:
                on_select(i)
        elif what == lib.FIN_TOLD_ACTIVATE:
            self.clicked_x = b
            self.activated(i)
            self.clicked_x = -1.0
        elif what == lib.FIN_TOLD_PICK:
            on_pick = self._on_pick
            if on_pick is not None:
                on_pick(i)
        elif what == lib.FIN_TOLD_MOVE:
            on_move = self._on_move
            if on_move is not None:
                on_move(i, int(b))


class TreeNode:
    """A row of a TreeView, with the ones under it. `data` is the program's."""

    def __init__(
        self,
        text: str,
        children: "list[TreeNode] | None" = None,
        *,
        open: bool = False,
        data: Any = None,
    ) -> None:
        self.text = text
        self.children: list[TreeNode] = children if children is not None else []
        self.open = open
        self.data = data


class TreeView(ListView):
    """Rows that open to show the ones under them."""

    def __init__(
        self,
        nodes: list[TreeNode] | None = None,
        *,
        on_select: Callable[[int], None] | None = None,
        on_activate: Callable[[int], None] | None = None,
        row_height: float = 24.0,
        wrap: bool = False,
    ) -> None:
        super().__init__(
            on_select=on_select,
            on_activate=on_activate,
            row_height=row_height,
            wrap=wrap,
            kind="TreeView",
        )
        self.nodes: list[TreeNode] = nodes if nodes is not None else []
        self._all: list[TreeNode] = []  # by the numbers that they have in C++
        self._deep: list[int] = []
        self._send_nodes()
        if type(self) is TreeView:
            no_calls(self.id)
        else:
            lib.fin_list_by_program(self.id, 1)

    def _send_nodes(self) -> None:
        lib.fin_list_cut(self.id, 0)
        self._all.clear()
        self._deep.clear()
        self._add_nodes(self.nodes, 0)
        lib.fin_list_changed(self.id, 0)

    def _add_nodes(self, nodes: list[TreeNode], depth: int) -> None:
        for n in nodes:
            lib.fin_tree_add(self.id, n.text.encode(), depth, 1 if n.open else 0)
            self._all.append(n)
            self._deep.append(depth)
            self._add_nodes(n.children, depth + 1)

    def refresh(self, first: int = 0) -> None:
        """The nodes changed, or were opened or closed. The chosen node stays chosen."""
        controls[self.id] = self
        chosen = self.selected_node
        self._send_nodes()
        self.selected_node = chosen

    @property
    def shown_nodes(self) -> list[TreeNode]:
        """The ones that show, a row each."""
        return [self._all[self._node(i)] for i in range(self.shown_count())]

    @property
    def depths(self) -> list[int]:
        return [self._deep[self._node(i)] for i in range(self.shown_count())]

    def shown_count(self) -> int:
        n = 0
        while self._node(n) >= 0:
            n += 1
        return n

    def _node(self, row: int) -> int:
        n: int = lib.fin_tree_node(self.id, row)
        return n

    def count(self) -> int:
        return self.shown_count()

    @property
    def selected_node(self) -> TreeNode | None:
        i = self.selected
        n = self._node(i) if i >= 0 else -1
        return self._all[n] if n >= 0 else None

    @selected_node.setter
    def selected_node(self, node: TreeNode | None) -> None:
        self.selected = -1
        i = 0
        for n in self.shown_nodes:
            if n is node:
                self.selected = i
            i += 1

    def set_open(self, node: TreeNode, on: bool) -> None:
        node.open = on
        for i in range(len(self._all)):
            if self._all[i] is node:
                controls[self.id] = self
                lib.fin_tree_open(self.id, i, 1 if on else 0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_OPEN:
            self._all[int(a)].open = b != 0.0
        else:
            super().told(what, a, b, text)
