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
)
from finlet.widgets import draw_arrow, draw_cross

GRIP: Final = 14.0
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


class InnerGrip(Control):
    """The corner that resizes an InnerWindow."""

    def __init__(self, box: "InnerWindow") -> None:
        super().__init__(type_name="DockGrip")
        self.box = box
        self.grab_x = 0.0
        self.grab_y = 0.0
        setup(self.id, lib.FIN_CURSOR, 10.0)
        setup(self.id, lib.FIN_Z, 1.0)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self.grab_x = e.x
            self.grab_y = e.y
            self.box.bring_to_front()
            return True
        if e.kind == "drag" and e.button == "left":
            box = self.box
            w = box.width + e.x - self.grab_x
            h = box.height + e.y - self.grab_y
            box.resize(max(w, 80.0), max(h, box.bar_height + 24.0))
            return True
        return e.kind in ("up", "drag_start", "click")

    def draw(self, p: Painter) -> None:
        ink = self.box.style_color("border_color")
        for i in range(2):
            by = 4.0 + 4.0 * float(i)
            p.line(GRIP - 3.0, GRIP - 3.0 - by, GRIP - 3.0 - by, GRIP - 3.0, 1.0, ink)


class InnerWindow(Control):
    """A window inside a window: a control with a title that the user moves, resizes, folds and
    closes. Put it into a `Panel` or a root, at `x` and `y`; a size of 0 is what `body` needs.

    With `on_close` it has a cross, which calls that; the program closes it with `destroy`, or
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
        self._grab_x = 0.0
        self._grab_y = 0.0
        self.body = VBox()
        self.grip: InnerGrip | None = None
        setup(self.id, lib.FIN_CLIPS, 1.0)
        setup(self.id, lib.FIN_Z, float(_next_front()))
        if content is not None:
            self.body.add_child(content.options(grow=1.0))
        adopt(self.id, self.children, self.body)
        if resizable:
            grip = InnerGrip(self)
            self.grip = grip
            adopt(self.id, self.children, grip)

    @property
    def bar_height(self) -> float:
        return self.style_number("tab_height", 28.0)

    def content_size(self, width: float) -> tuple[float, float]:
        w = self.text_look("bar").width(self.title) + 60.0
        if self.folded:
            return w, self.bar_height
        bw, bh = self.body.min_size
        return max(w, bw + 16.0), self.bar_height + bh + 16.0

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        top = self.bar_height
        self.body.place_at(
            x + 8.0, y + top + 8.0, max(width - 16.0, 0.0), max(height - top - 16.0, 0.0)
        )
        grip = self.grip
        if grip is not None:
            grip.place_at(x + width - GRIP, y + height - GRIP, GRIP, GRIP)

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
        grip = self.grip
        if grip is not None:
            grip.visible = not on
        self.resize(w, 0.0 if on else self._height)
        self.mark_layout()

    def ui_event(self, e: UIEvent) -> bool:
        on_close = self.on_close
        if e.kind == "down":
            self.bring_to_front()
            if e.target is not self or e.button != "left":
                return e.target is self
            self._moving = e.y < self.bar_height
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
            return True
        if e.kind == "up" or e.kind == "cancel":
            self._moving = False
            return True
        if e.kind == "click" and e.button == "left" and e.y < self.bar_height:
            if on_close is not None and e.x >= self.width - 24.0:
                on_close()
            elif self.collapsible and (e.x < 22.0 or e.clicks == 2):
                self.fold(not self.folded)
            return True
        return e.kind == "drag_start" or e.kind == "click"

    def draw(self, p: Painter) -> None:
        w = self.width
        top = self.bar_height
        p.box(self, "", 0.0, 0.0, w, self.height)
        p.box(self, "bar", 1.0, 1.0, max(w - 2.0, 0.0), top - 1.0)
        if not self.folded:  # square below, where the body goes on
            c = self.style_color("background", 0, "bar")
            p.rect(1.0, top - 10.0, max(w - 2.0, 0.0), 10.0, c)
            p.rect(
                1.0, top - 1.0, max(w - 2.0, 0.0), 1.0, self.style_color("border_color", 0, "bar")
            )
        look = self.text_look("bar")
        left = 10.0
        y = top * 0.5
        if self.collapsible:
            draw_arrow(p, "right" if self.folded else "down", 13.0, y, 4.0, look.color)
            left = 24.0
        room = max(w - left - 28.0, 0.0)
        p.text_box(self.title, left, 0.0, room, top, look, overflow="ellipsis")
        if self.on_close is not None:
            x = w - 14.0
            draw_cross(p, x, y, 4.0, look.color)


_front: list[int] = [0]  # the highest z of an InnerWindow


def _next_front() -> int:
    _front[0] = _front[0] + 1 if _front[0] < 800 else 1  # (below the dialogs and menus)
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
