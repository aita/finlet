"""Containers that the user works: Split, with lines that move, and Tabs; Collapsing, which opens
and closes; InnerWindow; and ZoomView."""

from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.control import (
    CALL_ARRANGE,
    CALL_USUAL,
    CUSTOM,
    Control,
    Painter,
    TextLook,
    UIEvent,
    VBox,
    adopt,
    setup,
    state_mask,
)
from finlet.widgets import draw_arrow, draw_cross

EDGE: Final = 5.0  # how wide the sides are that resize an InnerWindow
SHADOW: Final = 24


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


# ---- what opens, moves and zooms ----


class CollapsingHeader(Control):
    """The line that opens and closes a Collapsing."""

    def __init__(self, text: str) -> None:
        super().__init__(type_name="Collapsing")
        self.fold: Collapsing | None = None
        self.text = text
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        w, h = look.measure(self.text)
        return w + look.size * 1.2, h

    def ui_event(self, e: UIEvent) -> bool:
        fold = self.fold
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            if fold is not None:
                fold.toggle()
            return True
        if e.kind == "key" and (e.key == "left" or e.key == "right"):
            if fold is not None and fold.is_open != (e.key == "right"):
                fold.toggle()
            return True
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        s = look.size
        fold = self.fold
        way = "down" if fold is not None and fold.is_open else "right"
        draw_arrow(p, way, x + s * 0.4, y + h * 0.5, s * 0.3, look.color)
        p.text_box(self.text, x + s * 1.2, y, max(w - s * 1.2, 0.0), h, look, overflow="ellipsis")


class Collapsing(VBox):
    """A heading that shows and hides what is in `body`."""

    def __init__(
        self,
        text: str,
        *content: Control,
        is_open: bool = False,
        on_change: Callable[[bool], None] | None = None,
    ) -> None:
        super().__init__()
        self.on_change = on_change
        self._open = is_open
        self.body = VBox()
        self.header = CollapsingHeader(text)
        self.body.set_padding(18.0, 2.0, 0.0, 4.0)
        self.body.add(*content)
        self.body.visible = is_open
        adopt(self.id, self.children, self.header)
        adopt(self.id, self.children, self.body)
        self.header.fold = self

    @property
    def is_open(self) -> bool:
        return self._open

    @is_open.setter
    def is_open(self, on: bool) -> None:
        self._open = on
        self.body.visible = on

    def toggle(self) -> None:
        """As the user does it."""
        self.is_open = not self._open
        on_change = self.on_change
        if on_change is not None:
            on_change(self._open)


class InnerEdge(Control):
    """A side or a corner of an InnerWindow, which resizes it: `dx` and `dy` say which way."""

    def __init__(self, box: "InnerWindow", dx: int, dy: int) -> None:
        super().__init__(type_name="DockGrip")
        self.box = box
        self.dx = dx
        self.dy = dy
        self.grab_x = 0.0
        self.grab_y = 0.0
        shape = 8.0 if dy == 0 else 9.0 if dx == 0 else 10.0 if dx == dy else 11.0
        setup(self.id, lib.FIN_CURSOR, shape)
        setup(self.id, lib.FIN_Z, 2.0 if dx != 0 and dy != 0 else 1.0)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self.grab_x = e.x
            self.grab_y = e.y
            self.box.bring_to_front()
            return True
        if e.kind == "drag" and e.button == "left":
            self.box.pull(self.dx, self.dy, e.x - self.grab_x, e.y - self.grab_y)
            return True
        return e.kind in ("up", "drag_start", "click")


class FrameButton(Control):
    """A button of an InnerWindow's title bar, as high as that: it closes or folds the window."""

    def __init__(self, box: "InnerWindow", closes: bool) -> None:
        super().__init__(type_name="FrameButton")
        self.box = box
        self.closes = closes
        if closes:
            self.set_classes("close")
        setup(self.id, lib.FIN_Z, 1.0)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down":
            self.box.bring_to_front()
        elif e.kind == "click" and e.button == "left":
            box = self.box
            on_close = box.on_close
            if not self.closes:
                box.fold(not box.folded)
            elif on_close is not None:
                on_close()
        return e.kind in ("down", "up", "click", "drag_start", "drag")

    def draw(self, p: Painter) -> None:
        box = self.box
        w, h = self.width, self.height
        if w < 1.0:  # not wanted
            return
        back = self.style_color("background")
        if back != 0:
            # Round where the window is.
            r = max(box.style_number("radius") - 1.0, 0.0)
            if box.last_button() is self and r > 0.0:
                p.rect(0.0, 0.0, w, h, back, r)
                p.rect(0.0, 0.0, w - r, h, back)
                if not box.folded:
                    p.rect(0.0, r, w, h - r, back)
            else:
                p.rect(0.0, 0.0, w, h, back)
        ink = self.style_color("text_color", box.title_color())
        x = w * 0.5
        y = h * 0.5
        if self.closes:
            draw_cross(p, x, y, 4.5, ink)
        elif box.folded:
            p.outline(x - 4.5, y - 4.5, 9.0, 9.0, 1.0, ink, 1.5)
        else:
            p.rect(x - 5.0, y, 10.0, 1.0, ink)


class InnerWindow(Control):
    """A window inside a window, in a frame like the system's: the user moves it by its title,
    resizes it at its sides, folds it to the title and closes it. Put it into a `Panel` or a root, at `x` and `y`; a size of 0 is what `body` needs.
    It stays inside that control, also when that gets smaller.

    With `on_close` it has a button for that, which calls it; the program closes it with `destroy`, or
    hides it. (A window of the system is `App.open_window`.)
    """

    def __init__(
        self,
        title: str,
        content: Control | None = None,
        *,
        x: float = 20.0,
        y: float = 20.0,
        width: float = 0.0,
        height: float = 0.0,
        resizable: bool = True,
        collapsible: bool = True,
        on_close: Callable[[], None] | None = None,
    ) -> None:
        super().__init__(
            x, y, width, height,
            type_name="InnerWindow", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE,
        )  # fmt: skip
        self.title = title
        self.on_close = on_close
        self.collapsible = collapsible
        self.folded = False
        self._height = height  # before it was folded
        self._moving = False
        self._moved = False  # (then its click is none)
        self._grab_x = 0.0
        self._grab_y = 0.0
        self._put_back = False
        self.body = VBox()
        self.body.options(padding=8.0)
        self.edges: list[InnerEdge] = []
        self.buttons: list[FrameButton] = []
        setup(self.body.id, lib.FIN_CLIPS, 1.0)
        setup(self.id, lib.FIN_Z, float(_next_front()))
        if content is not None:
            self.body.add_child(content.options(grow=1.0))
        adopt(self.id, self.children, self.body)
        _windows.append(self)
        for closes in (False, True):
            button = FrameButton(self, closes)
            self.buttons.append(button)
            adopt(self.id, self.children, button)
        if resizable:
            for dy in range(-1, 2):
                for dx in range(-1, 2):
                    if dx != 0 or dy != 0:
                        edge = InnerEdge(self, dx, dy)
                        self.edges.append(edge)
                        adopt(self.id, self.children, edge)

    def on_destroyed(self) -> None:
        if self in _windows:
            _windows.remove(self)

    @property
    def bar_height(self) -> float:
        return self.style_number("tab_height", 28.0)

    def last_button(self) -> FrameButton:
        """The one in the corner."""
        return self.buttons[1 if self.on_close is not None else 0]

    def title_color(self) -> int:
        """That of the front window, or of one behind."""
        if self.z_index == _front[0]:
            return self.text_look("bar").color
        return self.style_color("text_color", 0, "bar", state_mask("disabled"))

    def _buttons_width(self) -> float:
        n = (1 if self.collapsible else 0) + (1 if self.on_close is not None else 0)
        return float(n * round(self.bar_height * 1.3))

    def content_size(self, width: float) -> tuple[float, float]:
        w = self.text_look("bar").width(self.title) + 24.0 + self._buttons_width()
        if self.folded:
            return w, self.bar_height
        bw, bh = self.body.min_size
        return max(w, bw), self.bar_height + bh

    def _inside(self, x: float, y: float) -> tuple[float, float]:
        """The nearest place where all of it is in its parent, or its title if it is too big."""
        parent = self.parent
        if parent is None:
            return x, y
        return (
            max(min(x, parent.width - self.width), 0.0),
            max(min(y, parent.height - self.height), 0.0),
        )

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        left, up = self._inside(self.x, self.y)
        if abs(left - self.x) < 0.01 and abs(up - self.y) < 0.01:
            self._put_back = False
        elif not self._put_back:  # (once: in a row or a column it has no place of its own)
            self._put_back = True
            self.options(x=left, y=up)
            self.place_at(left, up, self.width, self.height)
        top = self.bar_height
        self.body.place_at(x, y + top, width, max(height - top, 0.0))
        # Beside the border, from the right.
        each = float(round(top * 1.3))
        right = x + width - 1.0
        for closes in (True, False):
            wanted = self.on_close is not None if closes else self.collapsible
            w = each if wanted else 0.0
            right -= w
            high = top - 2.0 if self.folded else top - 1.0
            self.buttons[1 if closes else 0].place_at(right, y + 1.0, w, high if wanted else 0.0)
        for e in self.edges:
            long = 2.0 * EDGE
            if e.dx != 0 and e.dy != 0:
                e.place_at(
                    x if e.dx < 0 else x + width - long,
                    y if e.dy < 0 else y + height - long,
                    long,
                    long,
                )
            elif e.dx != 0:
                e.place_at(x if e.dx < 0 else x + width - EDGE, y, EDGE, height)
            else:  # (the upper one leaves the title bar to moving)
                thick = 3.0 if e.dy < 0 else EDGE
                e.place_at(x, y if e.dy < 0 else y + height - thick, width, thick)

    def pull(self, dx: int, dy: int, by_x: float, by_y: float) -> None:
        """Moves a side (`dx`, `dy`: -1, 0 or 1), and leaves the one across from it."""
        w = max(self.width + by_x * float(dx), max(self._buttons_width() + 40.0, 80.0))
        h = max(self.height + by_y * float(dy), self.bar_height + 24.0)
        parent = self.parent
        if parent is not None:
            w = min(w, self.x + self.width if dx < 0 else max(parent.width - self.x, self.width))
            h = min(h, self.y + self.height if dy < 0 else max(parent.height - self.y, self.height))
        if dx < 0:
            self.options(x=self.x + self.width - w)
        if dy < 0:
            self.options(y=self.y + self.height - h)
        self.resize(w, h)

    def bring_to_front(self) -> None:
        """Over the others in the same control."""
        if self.z_index != _front[0]:
            self.z_index = _next_front()

    def fold(self, on: bool) -> None:
        """Leaves only the title, or shows all again."""
        if on == self.folded:
            return
        w = self.width
        if on:
            self._height = self._two(lib.FIN_SIZE)[1]
        self.folded = on
        self.body.visible = not on
        for edge in self.edges:
            edge.visible = not on
        self.resize(w, 0.0 if on else self._height)
        self.mark_layout()

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down":
            self.bring_to_front()
            if e.target is not self or e.button != "left":
                return e.target is self
            self._moving = e.y < self.bar_height
            self._moved = False
            self._grab_x = e.x
            self._grab_y = e.y
            return True
        if e.target is not self:
            return False
        if e.kind == "drag" and self._moving:
            x, y = self._inside(self.x + e.x - self._grab_x, self.y + e.y - self._grab_y)
            self.options(x=x, y=y)
            self._moved = True
            return True
        if e.kind == "up" or e.kind == "cancel":
            self._moving = False
            return True
        if e.kind == "click" and e.button == "left" and e.y < self.bar_height:
            if self.collapsible and e.clicks == 2 and not self._moved:
                self.fold(not self.folded)
            return True
        return e.kind == "drag_start" or e.kind == "click"

    def draw(self, p: Painter) -> None:
        w = self.width
        top = self.bar_height
        h = self.height
        r = self.style_number("radius")
        shade = self.style_color("background", 0, "shadow")
        if shade != 0:
            # Rings, softer the further they are, and more below. (Each place is painted once:
            # many thin coats would round to other colours on a dark ground.)
            p.rect(0.0, 10.0, w, h, shade, r)
            for i in range(2, SHADOW + 1, 2):
                by = float(i)
                soft = int(float(shade & 255) * (1.0 - (by - 1.0) / float(SHADOW)) + 0.5)
                color = (shade & ~255) | soft
                p.outline(-by, 10.0 - by, w + 2.0 * by, h + 2.0 * by, 2.0, color, r + by)
        # The grounds end under the border, so that only that makes the edge.
        line = self.style_number("border_width")
        by = line * 0.5
        wide = max(w - line, 0.0)
        bar = self.style_color("background", 0, "bar")
        if self.folded:
            p.rect(by, by, wide, h - line, bar, r - by)
        else:
            p.rect(by, by, wide, h - line, self.style_color("background"), r - by)
            p.rect(by, by, wide, top - by, bar, r - by)
            p.rect(by, top - r, wide, r, bar)
        p.outline(0.0, 0.0, w, h, line, self.style_color("border_color"), r)
        look = self.text_look("bar")
        look.color = self.title_color()
        room = max(w - 20.0 - self._buttons_width(), 0.0)
        p.text_box(self.title, 12.0, 0.0, room, top, look, overflow="ellipsis")


_front: list[int] = [0]  # the highest z of an InnerWindow
_windows: list[InnerWindow] = []  # all there are


def _next_front() -> int:
    if _front[0] >= 800:  # (below the dialogs and menus) they are numbered anew, in their order
        order = [(_windows[i].z_index, i) for i in range(len(_windows))]
        order.sort()
        for k in range(len(order)):
            _windows[order[k][1]].z_index = k + 1
        _front[0] = len(order)
    _front[0] += 1
    return _front[0]


class ZoomView(Control):
    """Shows a control bigger or smaller: the wheel zooms, and a drag beside its widgets, or with
    the middle button, moves it."""

    def __init__(
        self, content: Control, *, zoom: float = 1.0, least: float = 0.1, most: float = 8.0
    ) -> None:
        super().__init__(type_name="ZoomView", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.content = content
        self.zoom = zoom
        self.least = least
        self.most = most
        self.view_x = 0.0  # where the content's corner is
        self.view_y = 0.0
        self._last_x = 0.0
        self._last_y = 0.0
        setup(self.id, lib.FIN_CLIPS, 1.0)
        setup(content.id, lib.FIN_PIVOT, 0.0, 0.0)
        setup(content.id, lib.FIN_SCALE, zoom)
        adopt(self.id, self.children, content)

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        w, h = self.content.min_size
        self.content.place_at(self.view_x, self.view_y, w, h)

    def _moved(self) -> None:
        self.content.scale = self.zoom
        self.mark_layout()

    def move_view(self, x: float, y: float) -> None:
        """Puts the content's corner there."""
        self.view_x = x
        self.view_y = y
        self._moved()

    def zoom_at(self, zoom: float, x: float, y: float) -> None:
        """Another zoom; what is at a place of the view stays there."""
        z = min(max(zoom, self.least), self.most)
        self.view_x = x - (x - self.view_x) * z / self.zoom
        self.view_y = y - (y - self.view_y) * z / self.zoom
        self.zoom = z
        self._moved()

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "wheel":
            if e.shift:
                self.move_view(self.view_x + e.delta_y * 40.0, self.view_y)
            else:
                self.zoom_at(self.zoom * pow(1.15, e.delta_y), e.x, e.y)
            return True
        if e.kind == "down" and (e.button == "left" or e.button == "middle"):
            self._last_x = e.x
            self._last_y = e.y
            return True
        if e.kind == "drag":
            dx = e.x - self._last_x
            dy = e.y - self._last_y
            self._last_x = e.x
            self._last_y = e.y
            self.move_view(self.view_x + dx, self.view_y + dy)
            return True
        return e.kind in ("up", "click", "drag_start")
