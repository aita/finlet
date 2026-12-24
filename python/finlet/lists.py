"""Rows, of which only the ones in view are drawn: ListView and TreeView."""

from collections.abc import Callable
from typing import Any

from _finlet import lib

from finlet.control import Control, Painter, Scroll, UIEvent, adopt, give_type, setup, state_mask


class Rows(Control):
    """All the rows of a ListView, as high as they are together."""

    def __init__(self) -> None:
        super().__init__(type_name="ListRow")
        self.view: ListView | None = None

    def content_size(self, width: float) -> tuple[float, float]:
        v = self.view
        if v is None:
            return 0.0, 0.0
        return v.row_width(), float(v.count()) * v.row_height

    def ui_event(self, e: UIEvent) -> bool:
        v = self.view
        return v.rows_event(e) if v is not None else False

    def draw(self, p: Painter) -> None:
        v = self.view
        if v is None:
            return
        top = v.scroll[1]
        first = max(int(top // v.row_height), 0)
        last = min(int((top + v.view_size[1]) // v.row_height) + 1, v.count())
        for i in range(first, last):
            states = 0
            if i in v.selection:
                states |= state_mask("selected")
            if i == v.current and v.focused:
                states |= state_mask("current")
            y = float(i) * v.row_height
            p.box(self, "", 0.0, y, self.width, v.row_height, states)
            v.draw_row(p, i, 0.0, y, self.width, v.row_height, states)
        if v.drop_at >= 0:
            p.rect(
                0.0,
                float(v.drop_at) * v.row_height - 1.0,
                self.width,
                2.0,
                self.style_color("text_color", 0xFFFFFFFF),
            )


class ListView(Scroll):
    """Rows of text to choose from. For more than text, override `count` and `draw_row`.

    `on_select` hears that the choice changed; `on_activate` a double click or Enter, on a row.
    With `on_move` the user may drag a row to another place: it gets where from and where to.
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
    ) -> None:
        super().__init__()
        self.items: list[str] = items if items is not None else []
        self.on_select = on_select
        self.on_activate = on_activate
        self.on_move = on_move
        self.on_pick: Callable[[int], None] | None = None  # a click on a row, chosen or not
        self.multiple = multiple
        self.row_height = row_height
        self.selection: set[int] = set()
        self.current = -1
        self.drop_at = -1
        self._mark = -1  # where a selection by Shift begins
        self._dragged = -1
        rows = Rows()
        self.rows = rows
        rows.view = self
        give_type(self.id, "ListView")
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)
        adopt(self.id, self.children, self.rows)

    # ---- for a view of something else to override ----

    def count(self) -> int:
        return len(self.items)

    def draw_row(
        self, p: Painter, i: int, x: float, y: float, width: float, height: float, states: int
    ) -> None:
        look = self.rows.text_look("", states)
        p.text_box(
            self.items[i], x + 6.0, y, max(width - 12.0, 0.0), height, look, overflow="ellipsis"
        )

    def row_width(self) -> float:
        """The least width that a row needs."""
        return 0.0

    # ---- the choice ----

    def refresh(self) -> None:
        """The rows changed."""
        n = self.count()
        self.selection = {i for i in sorted(self.selection) if i < n}
        self.current = min(self.current, n - 1)
        self.rows.mark_layout()

    @property
    def selected(self) -> int:
        """The row that is chosen; -1: none."""
        return sorted(self.selection)[0] if self.selection else -1

    @selected.setter
    def selected(self, i: int) -> None:
        """The program's: `on_select` does not hear it."""
        self.selection = {i} if 0 <= i < self.count() else set()
        self.current = i
        self._mark = i

    def choose(self, i: int, keep: bool = False, extend: bool = False) -> None:
        """As the user does it: `keep` the others (Ctrl), or `extend` to it (Shift)."""
        if i < 0 or i >= self.count():
            return
        chosen: set[int] = set()
        if extend and self.multiple and self._mark >= 0:
            for k in range(min(i, self._mark), max(i, self._mark) + 1):
                chosen.add(k)
        elif keep and self.multiple:
            chosen = set(self.selection)
            if i in chosen:
                chosen.remove(i)
            else:
                chosen.add(i)
            self._mark = i
        else:
            chosen.add(i)
            self._mark = i
        self.current = i
        self.reveal_row(i)
        if chosen != self.selection:
            self.selection = chosen
            on_select = self.on_select
            if on_select is not None:
                on_select(i)

    def reveal_row(self, i: int) -> None:
        x, y = self.scroll
        h = self.view_size[1]
        top = float(i) * self.row_height
        if top < y:
            self.scroll_to(x, top)
        elif top + self.row_height > y + h:
            self.scroll_to(x, top + self.row_height - h)

    def activate(self, i: int) -> None:
        on_activate = self.on_activate
        if on_activate is not None and 0 <= i < self.count():
            on_activate(i)

    def press_row(self, i: int, x: float, e: UIEvent) -> None:
        self.choose(i, e.primary, e.shift)

    def rows_event(self, e: UIEvent) -> bool:
        i = int(e.y // self.row_height) if e.y >= 0.0 else -1
        if e.kind == "down" and (e.button == "left" or e.button == "right"):
            self.grab_focus()
            if e.button == "left" or i not in self.selection:
                self.press_row(i, e.x, e)
            self._dragged = i if e.button == "left" and i < self.count() else -1
            return e.button == "left"
        if e.kind == "click" and e.button == "left":
            on_pick = self.on_pick
            if on_pick is not None and 0 <= i < self.count():
                on_pick(i)
            elif e.clicks == 2 and i < self.count():
                self.activate(i)
            return True
        if e.kind == "drag" and self.on_move is not None and self._dragged >= 0:
            if abs(e.y - e.start_y) > 4.0:
                self.drop_at = min(
                    max(int((e.y + self.row_height * 0.5) // self.row_height), 0), self.count()
                )
            return True
        if e.kind == "drag_start" and self.on_move is not None:
            return True
        if e.kind == "up" or e.kind == "cancel":
            to = self.drop_at
            before = self._dragged
            self.drop_at = -1
            self._dragged = -1
            on_move = self.on_move
            if e.kind == "up" and to >= 0 and on_move is not None:
                if to > before:
                    to -= 1
                if to != before:
                    on_move(before, to)
            return True
        return False

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "confirm":
            self.activate(self.current)
            return True
        if e.kind == "key":
            page = max(int(self.view_size[1] // self.row_height) - 1, 1)
            n = self.count()
            if e.key == "a" and e.primary and self.multiple:
                self.selection = set(range(n))
                return True
            steps = {"up": -1, "down": 1, "page_up": -page, "page_down": page, "home": -n, "end": n}
            by = steps.get(e.key, 0)
            if by != 0 and n > 0:
                self.choose(min(max(self.current + by, 0), n - 1), False, e.shift)
                return True
        return super().ui_event(e)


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
    ) -> None:
        super().__init__(on_select=on_select, on_activate=on_activate, row_height=row_height)
        self.nodes: list[TreeNode] = nodes if nodes is not None else []
        self.shown_nodes: list[TreeNode] = []
        self.depths: list[int] = []
        give_type(self.id, "TreeView")
        self._collect(self.nodes, 0)

    def _collect(self, nodes: list[TreeNode], depth: int) -> None:
        for n in nodes:
            self.shown_nodes.append(n)
            self.depths.append(depth)
            if n.open:
                self._collect(n.children, depth + 1)

    def refresh(self) -> None:
        """The nodes changed, or were opened or closed. The chosen node stays chosen."""
        chosen = self.selected_node
        self.shown_nodes.clear()
        self.depths.clear()
        self._collect(self.nodes, 0)
        self.selected_node = chosen
        super().refresh()

    def count(self) -> int:
        return len(self.shown_nodes)

    @property
    def selected_node(self) -> TreeNode | None:
        i = self.selected
        return self.shown_nodes[i] if 0 <= i < len(self.shown_nodes) else None

    @selected_node.setter
    def selected_node(self, node: TreeNode | None) -> None:
        self.selected = -1
        for i in range(len(self.shown_nodes)):
            if self.shown_nodes[i] is node:
                self.selected = i

    def set_open(self, node: TreeNode, on: bool) -> None:
        if node.open != on:
            node.open = on
            self.refresh()

    def _indent(self) -> float:
        return self.style_number("indent", 16.0)

    def press_row(self, i: int, x: float, e: UIEvent) -> None:
        if 0 <= i < len(self.shown_nodes):
            node = self.shown_nodes[i]
            left = float(self.depths[i]) * self._indent()
            if node.children and left <= x < left + 20.0:
                self.set_open(node, not node.open)
                return
        super().press_row(i, x, e)

    def activate(self, i: int) -> None:
        if 0 <= i < len(self.shown_nodes):
            node = self.shown_nodes[i]
            if node.children:
                self.set_open(node, not node.open)
        super().activate(i)

    def ui_event(self, e: UIEvent) -> bool:
        if (
            e.kind == "key"
            and (e.key == "left" or e.key == "right")
            and 0 <= self.current < len(self.shown_nodes)
        ):
            i = self.current
            node = self.shown_nodes[i]
            if e.key == "right":
                if node.children and not node.open:
                    self.set_open(node, True)
                elif node.children:
                    self.choose(i + 1)
            elif node.open and node.children:
                self.set_open(node, False)
            else:
                depth = self.depths[i]
                while i > 0 and self.depths[i] >= depth:
                    i -= 1
                if self.depths[i] < depth:
                    self.choose(i)
            return True
        return super().ui_event(e)

    def draw_row(
        self, p: Painter, i: int, x: float, y: float, width: float, height: float, states: int
    ) -> None:
        node = self.shown_nodes[i]
        look = self.rows.text_look("", states)
        x += float(self.depths[i]) * self._indent()
        if node.children:
            cx = x + 10.0
            cy = y + height * 0.5
            if node.open:
                p.shape([(cx - 4.0, cy - 2.0), (cx + 4.0, cy - 2.0), (cx, cy + 3.0)], look.color)
            else:
                p.shape([(cx - 2.0, cy - 4.0), (cx + 3.0, cy), (cx - 2.0, cy + 4.0)], look.color)
        p.text_box(
            node.text, x + 20.0, y, max(width - x - 24.0, 0.0), height, look, overflow="ellipsis"
        )
