"""Containers that the user opens, moves and zooms: Collapsing, InnerWindow and ZoomView."""

from collections.abc import Callable
from typing import Final

from _finlet import lib

from finlet.control import (
    CALL_ARRANGE,
    CALL_USUAL,
    CUSTOM,
    Control,
    Painter,
    UIEvent,
    VBox,
    adopt,
    setup,
    state_mask,
)
from finlet.widgets import draw_arrow, draw_cross

EDGE: Final = 5.0  # how wide the sides are that resize an InnerWindow
SHADOW: Final = 24
KEEP: Final = 40.0  # so much of an InnerWindow stays where the pointer can get it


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

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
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
        if dx < 0:
            self.options(x=self.x + self.width - w)
        if dy < 0:
            self.options(y=max(self.y + self.height - h, 0.0))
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
            x = self.x + e.x - self._grab_x
            y = self.y + e.y - self._grab_y
            parent = self.parent
            if parent is not None:
                x = min(max(x, KEEP - self.width), parent.width - KEEP)
                y = min(max(y, 0.0), max(parent.height - self.bar_height, 0.0))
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
