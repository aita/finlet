"""Panes of a window: Split, with lines that move, and Tabs."""

from collections.abc import Callable

from _finlet import lib

from finlet.control import (
    CALL_ARRANGE,
    CALL_USUAL,
    CUSTOM,
    Control,
    Painter,
    TextLook,
    UIEvent,
    adopt,
    setup,
    state_mask,
)

from finlet.widgets import draw_cross


class Divider(Control):
    """The line between two panes of a Split."""

    def __init__(self, split: "Split", index: int) -> None:
        super().__init__(type_name="Split")
        self.split = split
        self.index = index
        self.grab = 0.0
        self.set_cursor("resize_ew" if split.direction == "row" else "resize_ns")

    def ui_event(self, e: UIEvent) -> bool:
        split = self.split
        at = e.x if split.direction == "row" else e.y
        if e.kind == "down" and e.button == "left":
            self.grab = at
            return True
        if e.kind == "drag" and e.button == "left":
            split.drag(self.index, at - self.grab)
            return True
        return e.kind == "drag_start" or e.kind == "up" or e.kind == "click"

    def draw(self, p: Painter) -> None:
        draw_divider(p, self, self.split.direction == "row")


def draw_divider(p: Painter, c: Control, upright: bool) -> None:
    """A thin line along the middle, thicker under the pointer."""
    w, h = c.width, c.height
    p.box(c, "divider", 0.0, 0.0, w, h)
    line = 3.0 if c.hovered or c.held else 1.0
    color = c.style_color("border_color", 0, "divider")
    if upright:
        p.rect((w - line) * 0.5, 0.0, line, h, color)
    else:
        p.rect(0.0, (h - line) * 0.5, w, line, color)


class Split(Control):
    """Panes side by side ("row") or one above the other ("column"), by their weights: a pane of
    weight 0 keeps its own size, and the others share the rest."""

    def __init__(self, direction: str = "row", *panes: Control) -> None:
        super().__init__(type_name="Split", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.direction = direction
        self.panes: list[Control] = []
        self.weights: list[float] = []
        self.sizes: list[float] = []  # of those of weight 0; below 0: as it needs
        self.dividers: list[Divider] = []
        self.shown_sizes: list[float] = []
        self.on_change: Callable[[], None] | None = None
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        for c in panes:
            self.add_pane(c)

    def add_pane(self, pane: Control, weight: float = 1.0, size: float = -1.0) -> None:
        if self.panes:
            d = Divider(self, len(self.dividers))
            self.dividers.append(d)
            self.add_child(d)
        self.panes.append(pane)
        self.weights.append(weight)
        self.sizes.append(size)
        self.add_child(pane)

    def content_size(self, width: float) -> tuple[float, float]:
        line = self.style_number("thickness", 5.0)
        w = 0.0
        h = 0.0
        for c in self.panes:
            cw, ch = c.min_size
            if self.direction == "row":
                w += cw + line
                h = max(h, ch)
            else:
                w = max(w, cw)
                h += ch + line
        return w, h

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        n = len(self.panes)
        if n == 0:
            return
        row = self.direction == "row"
        line = self.style_number("thickness", 5.0)
        room = max((width if row else height) - line * float(n - 1), 0.0)
        fixed = 0.0
        weight = 0.0
        got: list[float] = []
        for i in range(n):
            if self.weights[i] > 0.0:
                weight += self.weights[i]
                got.append(0.0)
            else:
                w, h = self.panes[i].min_size
                size = self.sizes[i] if self.sizes[i] >= 0.0 else (w if row else h)
                size = min(size, max(room - fixed, 0.0))
                fixed += size
                got.append(size)
        for i in range(n):
            if self.weights[i] > 0.0:
                got[i] = max(room - fixed, 0.0) * self.weights[i] / weight
        self.shown_sizes = got
        at = x if row else y
        for i in range(n):
            if i > 0:
                if row:
                    self.dividers[i - 1].place_at(at, y, line, height)
                else:
                    self.dividers[i - 1].place_at(x, at, width, line)
                at += line
            if row:
                self.panes[i].place_at(at, y, got[i], height)
            else:
                self.panes[i].place_at(x, at, width, got[i])
            at += got[i]

    def drag(self, i: int, by: float) -> None:
        """Moves the line after pane i, as the user does it."""
        got = self.shown_sizes
        if i + 1 >= len(got):
            return
        least = 24.0
        by = max(min(by, got[i + 1] - least), least - got[i])
        total = 0.0
        for k in range(len(got)):
            if self.weights[k] > 0.0:
                total += self.weights[k]
        got[i] += by
        got[i + 1] -= by
        for k in range(len(got)):
            if self.weights[k] > 0.0:
                self.weights[k] = max(got[k], 0.001)
            else:
                self.sizes[k] = got[k]
        self.mark_layout()
        on_change = self.on_change
        if on_change is not None:
            on_change()


class TabPage(Control):
    """What a tab shows. `on_close`, when it is given, gives the tab a cross."""

    def __init__(
        self, title: str, content: Control | None = None, on_close: Callable[[], None] | None = None
    ) -> None:
        super().__init__(type_name="TabPage", layout=1)
        self.title = title
        self.on_close = on_close
        if content is not None:
            content.set_anchor("full")
            adopt(self.id, self.children, content)


def tab_spots(look: TextLook, pages: list[TabPage], room: float) -> list[tuple[float, float]]:
    """The x and the width of each page's tab in a strip that wide."""
    out: list[tuple[float, float]] = []
    x = 0.0
    for page in pages:
        w = look.width(page.title) + 28.0 + (14.0 if page.on_close is not None else 0.0)
        out.append((x, w))
        x += w
    total = x
    if total > room and total > 0.0:  # they share what there is
        by = room / total
        out = [(tx * by, tw * by) for tx, tw in out]
    return out


def tab_at(spots: list[tuple[float, float]], x: float) -> int:
    """The tab there; -1: none."""
    for i in range(len(spots)):
        if spots[i][0] <= x < spots[i][0] + spots[i][1]:
            return i
    return -1


def draw_tabs(
    p: Painter,
    of: Control,
    pages: list[TabPage],
    spots: list[tuple[float, float]],
    selected: int,
    top: float,
) -> None:
    """The strip along the top of a control, with a tab for each page."""
    p.box(of, "strip", 0.0, 0.0, of.width, top)
    line = of.style_color("border_color", 0, "strip")
    p.rect(0.0, top - 1.0, of.width, 1.0, line)
    mark = of.style_number("tab_line", 2.0)  # of the chosen one, above or below
    low = of.style_number("tab_line_low") > 0.0
    gap = of.style_number("tab_gap", 1.0)  # a line between them
    for i in range(len(spots)):
        x, tw = spots[i]
        states = state_mask("selected") if i == selected else 0
        page = pages[i]
        # (Their borders lie on each other, not side by side.)
        p.box(of, "tab", x, 0.0, tw if gap > 0.0 else tw + 1.0, top, states)
        look = of.text_look("tab", states)
        cross = 14.0 if page.on_close is not None else 0.0
        if i == selected:
            if of.style_number("border_width", 0.0, "tab", states) > 0.0:  # open to its page
                back = of.style_color("background", 0, "tab", states)
                p.rect(x + 1.0, top - 1.0, tw - 2.0, 1.0, back)
            if mark > 0.0:
                ink = of.style_color("border_color", look.color, "tab", states)
                p.rect(x, top - mark if low else 0.0, tw, mark, ink)
        p.text_box(
            page.title,
            x + 14.0,
            0.0,
            max(tw - 28.0 - cross, 0.0),
            top,
            look,
            "center",
            overflow="ellipsis",
        )
        if cross > 0.0:
            cx = x + tw - 13.0
            draw_cross(p, cx, top * 0.5, 3.5, look.color)
    if gap > 0.0:  # (after all, whose sides would cover them)
        for x, tw in spots:
            p.rect(x + tw - gap, 0.0, gap, top, line)


class Tabs(Control):
    """Pages, one shown at a time, by the tabs on top."""

    def __init__(self, on_change: Callable[[int], None] | None = None) -> None:
        super().__init__(type_name="Tabs", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.pages: list[TabPage] = []
        self.on_change = on_change
        self._selected = 0
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    def add_page(self, page: TabPage, index: int = -1) -> TabPage:
        if index < 0:
            index = len(self.pages)
        self.pages.insert(index, page)
        self.add_child(page)
        if index <= self._selected and len(self.pages) > 1:
            self._selected += 1
        self._show()
        return page

    def remove_page(self, page: TabPage) -> None:
        """Takes a page out, and destroys it."""
        i = self.pages.index(page)
        self.pages.pop(i)
        page.destroy()
        if self._selected > i or self._selected >= len(self.pages):
            self._selected = max(self._selected - 1, 0)
        self._show()

    @property
    def selected(self) -> int:
        return self._selected

    @selected.setter
    def selected(self, i: int) -> None:
        self._selected = i
        self._show()

    @property
    def page(self) -> TabPage | None:
        return self.pages[self._selected] if 0 <= self._selected < len(self.pages) else None

    def _show(self) -> None:
        for i in range(len(self.pages)):
            self.pages[i].visible = i == self._selected

    def choose(self, i: int) -> None:
        """As the user does it."""
        if 0 <= i < len(self.pages) and i != self._selected:
            self.selected = i
            on_change = self.on_change
            if on_change is not None:
                on_change(i)

    def content_size(self, width: float) -> tuple[float, float]:
        w = 0.0
        h = 0.0
        for page in self.pages:
            pw, ph = page.min_size
            w = max(w, pw)
            h = max(h, ph)
        return w, h + self.style_number("tab_height", 28.0)

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        top = self.style_number("tab_height", 28.0)
        for page in self.pages:
            page.place_at(x, y + top, width, max(height - top, 0.0))

    def tab_places(self) -> list[tuple[float, float]]:
        """Each tab's x and width."""
        return tab_spots(self.text_look("tab"), self.pages, self.width)

    def _tab_at(self, x: float, y: float) -> int:
        if y >= self.style_number("tab_height", 28.0):
            return -1
        return tab_at(self.tab_places(), x)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.target is self:
            i = self._tab_at(e.x, e.y)
            if e.button == "left":
                self.choose(i)
            return i >= 0
        if e.kind == "click" and e.target is self:
            i = self._tab_at(e.x, e.y)
            if i < 0:
                return False
            x, w = self.tab_places()[i]
            on_close = self.pages[i].on_close
            if on_close is not None and (
                e.button == "middle" or (e.button == "left" and e.x >= x + w - 22.0)
            ):
                on_close()
            return True
        if e.kind == "key" and self.focused and (e.key == "left" or e.key == "right"):
            self.choose(self._selected + (1 if e.key == "right" else -1))
            return True
        if e.kind == "key" and e.key == "tab" and e.ctrl and self.pages:
            self.choose((self._selected + (-1 if e.shift else 1)) % len(self.pages))
            return True
        return False

    def draw(self, p: Painter) -> None:
        w = self.width
        p.box(self, "", 0.0, 0.0, w, self.height)
        top = self.style_number("tab_height", 28.0)
        draw_tabs(p, self, self.pages, self.tab_places(), self._selected, top)
        if self.focused:
            p.focus_ring(self, 0.0, 0.0, w, top)
