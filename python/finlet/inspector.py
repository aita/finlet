"""Looks into the running program: point at a control and see its size, its margins, and where each of
its style values comes from.

    ui.Shortcut("ctrl+shift+i", ui.toggle_inspector)
"""

from typing import Final

from _finlet import ffi, lib

from finlet.app import FrameCall, Window, animate, before_frames, closed_hooks, end_hooks
from finlet.control import (
    PANEL,
    Control,
    HBox,
    Painter,
    Scroll,
    Shortcut,
    TextLook,
    UIEvent,
    VBox,
    controls,
    setup,
    style_name,
)
from finlet.panes import InnerWindow
from finlet.widgets import Button

Z_INSPECTOR: Final = 3000  # over dialogs, toasts and tooltips
WIDTH: Final = 470.0
HEIGHT: Final = 360.0

MARGIN_COLOR: Final = 0xF0A04050
CONTENT_COLOR: Final = 0x4090F050
PADDING_COLOR: Final = 0x50C08060
LINE_COLOR: Final = 0x4090F0FF


def _short(v: float) -> str:
    text = f"{v:.1f}"
    return text[:-2] if text.endswith(".0") else text


def _sides(control: int, name: str) -> tuple[float, float, float, float]:
    s = lib.fin_style_sides(control, style_name(name), 0, -1)
    left: float = s.a
    top: float = s.b
    right: float = s.c
    bottom: float = s.d
    return left, top, right, bottom


def _color(text: str) -> int:
    """Of "#rrggbb" or "#rrggbbaa"; -1: it is none."""
    if not text.startswith("#"):
        return -1
    return int(text[1:] + ("ff" if len(text) == 7 else ""), 16)


class Report(Control):
    """Lines of a name, a value and where it comes from."""

    def __init__(self) -> None:
        super().__init__()
        self.lines: list[tuple[str, str, str]] = []

    def show(self, lines: list[tuple[str, str, str]]) -> None:
        if lines != self.lines:
            self.lines = lines
            self.mark_layout()

    def _columns(self, look: TextLook) -> tuple[float, float, float]:
        """How wide the names, the values with their colours, and the sources are."""
        a = b = c = 0.0
        for name, value, source in self.lines:
            a = max(a, look.width(name))
            b = max(b, look.width(value) + (look.size + 4.0 if _color(value) >= 0 else 0.0))
            c = max(c, look.width(source))
        return a + 12.0, b + 12.0, c

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        a, b, c = self._columns(look)
        return a + b + c, float(len(self.lines)) * (look.line_height + 2.0)

    def draw(self, p: Painter) -> None:
        look = self.text_look()
        faint = TextLook(look.font, look.size, (look.color & 0xFFFFFF00) | 0x99)
        a, b, _ = self._columns(look)
        y = 0.0
        for name, value, source in self.lines:
            base = y + look.baseline
            p.text(name, 0.0, base, faint)
            x = a
            color = _color(value)
            if color >= 0:
                s = look.size
                p.rect(x, base - s + 2.0, s, s, color, 2.0)
                p.outline(x, base - s + 2.0, s, s, 1.0, faint.color, 2.0)
                x += s + 4.0
            p.text(value, x, base, look)
            p.text(source, a + b, base, faint)
            y += look.line_height + 2.0


class Inspector(Control):
    """A layer over a window: it marks a control there, and tells about it in a window of its own, or
    in an inner window. While it picks, the pointer points at controls and does nothing else; a press
    chooses one."""

    def __init__(self, window: int = 0, separate: bool = True) -> None:
        super().__init__(layout=PANEL)
        self.target = 0  # by number: it may be a control that no Python has
        self.picking = False
        self.home = window
        self.call: FrameCall | None = None
        self.escape: Shortcut | None = None
        self.report = Report()
        self.body = VBox(gap=8.0)
        self.card: InnerWindow | None = None  # one of the two has the body
        self.own: Window | None = None
        self.mover = Button()
        setup(self.id, lib.FIN_ANCHOR, 0.0, 0.0, 1.0, 1.0)
        setup(self.id, lib.FIN_Z, float(Z_INSPECTOR))
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        scroll = Scroll(horizontal=True)
        scroll.add_child(self.report)
        scroll.options(grow=1.0)
        buttons = HBox(gap=6.0)
        buttons.add(Button("Pick", self.pick), Button("Parent", self.to_parent), self.mover)
        self.mover.on_press = self.move_over
        self.mover.visible = lib.fin_can_place() != 0
        self.body.add(buttons, scroll)
        self.call = before_frames(self.refresh)
        self.show_in(window)
        self.set_separate(separate)
        self.pick()

    def on_destroyed(self) -> None:
        call = self.call
        if call is not None:
            call.stop()
        self._forget_escape()
        _open.clear()
        own = self.own
        if own is not None:
            self.own = None
            own.on_closed = None
            own.close()

    @property
    def separate(self) -> bool:
        """Whether it tells in a window of its own."""
        return self.own is not None

    def set_separate(self, on: bool) -> None:
        """Puts what it tells into a window of its own, where the system has such windows, or into an
        inner window."""
        own = self.own
        card = self.card
        if (own is not None) if on else (card is not None):
            return
        self.body.remove()
        if card is not None:
            self.card = None
            card.destroy()
        if own is not None:
            self.own = None
            own.on_closed = None
            own.close()
        if not on or not self._open_own():
            inside = InnerWindow("Inspector", x=12.0, y=12.0, width=WIDTH, height=HEIGHT)
            inside.on_close = self.destroy
            inside.body.add_child(self.body.options(grow=1.0, padding=0.0))
            self.add_child(inside)
            self.card = inside
        self.mover.text = "Put inside" if self.separate else "Own window"

    def _open_own(self) -> bool:
        if lib.fin_can_place() == 0:
            return False
        # Beside the window it looks into, or over its right side when there is no room.
        size = lib.fin_window_size(self.home)
        area = lib.fin_window_work_area(self.home)
        x: float = min(size.x + 12.0, area.a + area.c - WIDTH - 12.0)
        n: int = lib.fin_window_open(b"Inspector", x, 0.0, WIDTH, HEIGHT, self.home, 0)
        if n == 0:
            return False
        w = Window(n, "Inspector")
        w.on_closed = self._own_closed
        w.root.add_child(self.body.options(anchor="full", padding=12.0))
        self.own = w
        return True

    def _own_closed(self) -> None:
        """The user closed it."""
        self.own = None
        self.destroy()

    def move_over(self) -> None:
        """From the one kind of window to the other; the next inspector opens in that, too."""
        self.set_separate(not self.separate)
        _choice[0] = self.separate

    def _forget_escape(self) -> None:
        escape = self.escape
        if escape is not None:
            escape.remove()
            self.escape = None

    def pick(self) -> None:
        """The pointer chooses, until a press or Escape."""
        if self.picking:
            return
        self.picking = True
        setup(self.id, lib.FIN_TAKES_POINTER, 1.0)
        setup(self.id, lib.FIN_MODAL, 1.0)
        self.set_cursor("crosshair")
        self.escape = Shortcut("escape", self.stop_picking)

    def stop_picking(self) -> None:
        self.picking = False
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_MODAL, 0.0)
        self._forget_escape()
        animate()

    def to_parent(self) -> None:
        """Chooses what the control is in."""
        up: int = lib.fin_control_parent(self.target)
        if up != 0:
            self.choose(up)

    def choose(self, control: int) -> None:
        """Tells about this control, by its number (`control.id`)."""
        self.stop_picking()
        self.target = control

    def _at(self, x: float, y: float) -> int:
        n: int = lib.fin_control_at(self.home, x, y, Z_INSPECTOR)
        return n

    def ui_event(self, e: UIEvent) -> bool:
        if not self.picking or e.phase != "target":
            return False
        if e.kind == "down":
            found = self._at(e.x, e.y)
            if found != 0:
                self.choose(found)
        return True

    def refresh(self) -> None:
        """Before each frame."""
        if self.picking:
            at = ffi.new("fin_vec2 *")
            if lib.fin_pointer_at(self.id, 0, at) != 0 and lib.fin_hovered(0) == self.id:
                self.target = self._at(at.x, at.y)
        self.report.show(self.lines())

    def lines(self) -> list[tuple[str, str, str]]:
        """What it tells: names, values and where they come from."""
        t = self.target
        if lib.fin_control_exists(t) == 0:
            return [("", "Point at a control", "")]
        out = [("control", ffi.string(lib.fin_selector_of(t)).decode(), "")]
        known = controls.get(t)
        if known is not None:
            out.append(("class", type(known).__name__, known.name))
        r = lib.fin_get(t, lib.FIN_WINDOW_RECT)
        own = lib.fin_get(t, lib.FIN_RECT)
        need = lib.fin_get(t, lib.FIN_NEEDED_SIZE)
        out.append(("size", f"{_short(own.c)} x {_short(own.d)}", ""))
        out.append(("needs", f"{_short(need.a)} x {_short(need.b)}", ""))
        out.append(("place", f"{_short(own.a)}, {_short(own.b)}", "in its parent"))
        out.append(("", f"{_short(r.a)}, {_short(r.b)}", "in the window"))
        for line in ffi.string(lib.fin_style_explain(t)).decode().split("\n"):
            parts = line.split("\t")
            if len(parts) == 3:
                out.append((parts[0], parts[1], parts[2]))
        return out

    def draw(self, p: Painter) -> None:
        t = self.target
        if lib.fin_control_exists(t) == 0 or lib.fin_window_of(t) != self.home:
            return
        r = lib.fin_get(t, lib.FIN_WINDOW_RECT)
        x: float = r.a
        y: float = r.b
        w: float = r.c
        h: float = r.d
        wide: float = lib.fin_get(t, lib.FIN_RECT).c
        scale = w / wide if wide > 0.0 else 1.0
        ml, mt, mr, mb = _sides(t, "margin")
        self._frame(
            p, x - ml * scale, y - mt * scale, w + (ml + mr) * scale, h + (mt + mb) * scale,
            ml * scale, mt * scale, mr * scale, mb * scale, MARGIN_COLOR,
        )  # fmt: skip
        pl, pt, pr, pb = _sides(t, "padding")
        self._frame(p, x, y, w, h, pl * scale, pt * scale, pr * scale, pb * scale, PADDING_COLOR)
        inner_w = max(w - (pl + pr) * scale, 0.0)
        inner_h = max(h - (pt + pb) * scale, 0.0)
        p.rect(x + pl * scale, y + pt * scale, inner_w, inner_h, CONTENT_COLOR)
        p.outline(x, y, w, h, 1.0, LINE_COLOR)

    def _frame(
        self, p: Painter, x: float, y: float, w: float, h: float,
        left: float, top: float, right: float, bottom: float, color: int,
    ) -> None:  # fmt: skip
        """The room between a rectangle and one inside it."""
        p.rect(x, y, w, top, color)
        p.rect(x, y + h - bottom, w, bottom, color)
        p.rect(x, y + top, left, max(h - top - bottom, 0.0), color)
        p.rect(x + w - right, y + top, right, max(h - top - bottom, 0.0), color)


_open: list[Inspector] = []
_choice: list[bool] = [True]  # a window of its own


def inspect(window: Window | None = None, separate: bool | None = None) -> Inspector | None:
    """Opens the inspector over a window, picking; or closes it, when it is open. It has a window of
    its own when `separate` is True, an inner one when it is False or the system has no such windows
    (a browser), and as the user left it last when nothing is said."""
    if len(_open) > 0:
        _open[0].destroy()
        return None
    if separate is not None:
        _choice[0] = separate
    i = Inspector(window.number if window is not None else 0, _choice[0])
    _open.append(i)
    return i


def toggle_inspector() -> None:
    """`inspect` for a shortcut or a menu."""
    inspect()


def _window_closed(window: int) -> None:
    if len(_open) > 0 and _open[0].home == window:
        _open[0].destroy()


closed_hooks.append(_window_closed)


def _ended() -> None:
    _open.clear()
    _choice[0] = True


end_hooks.append(_ended)
