"""What shows over the rest: menus, dropdowns, dialogs, tooltips and toasts.

Each lives inside its window, in a root control over the others. A menu's and a dialog's root is
modal: nothing behind it gets input until it closes. A menu or a tooltip that would not fit into the
window gets one of its own, where the system has such windows; the root stays, and gives it the keys.
"""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.app import Timer, Window, after, closed_hooks, end_hooks, hooks, left_hooks
from finlet.control import (
    CALL_ARRANGE,
    CALL_USUAL,
    CUSTOM,
    Center,
    Control,
    HBox,
    Painter,
    Panel,
    Scroll,
    Shortcut,
    UIEvent,
    VBox,
    adopt,
    controls,
    give_type,
    setup,
)
from finlet.widgets import Button, Label, Separator

Z_POPUP: Final = 1000
Z_DIALOG: Final = 900
Z_TOAST: Final = 1500
Z_TIP: Final = 2000


class Layer(Control):
    """A modal root over a window, that places popups; a press beside them closes it."""

    def __init__(self, on_closed: Callable[[], None] | None = None) -> None:
        super().__init__(layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.on_closed = on_closed
        self.anchors: list[tuple[float, float, float, float]] = []
        self.beside: list[bool] = []
        self.panels: list[Control] = []
        self.popups: list[int] = []  # the window of each panel that has its own, or -1
        self.places: list[tuple[float, float]] = []  # of those windows, in this one
        self.active: MenuPanel | None = None  # the one that gets the keys
        self.before: Control | None = None  # what had the focus
        self.home = -1  # the window it was opened in
        self.inside_only = False  # no popup gets a window of its own
        setup(self.id, lib.FIN_ANCHOR, 0.0, 0.0, 1.0, 1.0)
        setup(self.id, lib.FIN_MODAL, 1.0)
        setup(self.id, lib.FIN_Z, float(Z_POPUP))
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    def open(self, window: int) -> None:
        """Shows it. Then `put` the popups."""
        self.before = controls.get(lib.fin_focused(window))
        self.home = window
        self.show_in(window)
        _layers.append(self)

    def put(
        self, panel: Control, x: float, y: float, width: float, height: float, beside: bool = False
    ) -> None:
        """A popup below a rectangle of the window, or beside it (a submenu), where there is room."""
        self.panels.append(panel)
        self.anchors.append((x, y, width, height))
        self.beside.append(beside)
        self.popups.append(-1)
        self.places.append((0.0, 0.0))
        self.add_child(panel)
        w, h = panel.wanted() if isinstance(panel, MenuPanel) else panel.min_size
        if self.inside_only:
            return
        size = lib.fin_window_size(self.window)
        room_x: float = size.x
        room_y: float = size.y
        w = w if beside else max(w, width)
        px = x + width if beside else x
        py = y if beside else y + height
        if lib.fin_can_popup() == 0 or (px + w <= room_x and py + h <= room_y):
            return
        area = lib.fin_window_work_area(self.window)
        ax: float = area.a
        ay: float = area.b
        aw: float = area.c
        ah: float = area.d
        w = min(w, aw)
        h = min(h, ah)
        if beside and px + w > ax + aw and x - w >= ax:
            px = x - w
        if not beside and py + h > ay + ah and y - h >= ay:
            py = y - h
        px = max(ax, min(px, ax + aw - w))
        py = max(ay, min(py, ay + ah - h))
        n: int = lib.fin_window_open(b"", px, py, w, h, self.window, lib.FIN_WINDOW_POPUP)
        if n == 0:
            return
        panel.remove()
        panel.set_anchor("full")
        panel.set_number("radius", 0.0)  # (the window has corners)
        panel.show_in(n)
        self.popups[-1] = n
        # (Wayland's compositor may have moved it, to keep it on the screen.)
        at = ffi.new("fin_vec2 *")
        moved = lib.fin_window_map(n, self.window, at) != 0
        self.places[-1] = (at.x, at.y) if moved else (px, py)

    def place_of(self, level: int, inside: Control) -> tuple[float, float, float, float]:
        """Where something in a popup is, in the layer's window."""
        x, y, w, h = inside.window_rect
        px, py = self.places[level]
        return x + px, y + py, w, h

    def turn_to(self, panel: "MenuPanel") -> None:
        """Gives a menu the keys."""
        self.active = panel
        self.grab_focus()

    def depth(self) -> int:
        """How many popups are open."""
        return len(self.panels)

    def panel_at(self, i: int) -> Control:
        return self.panels[i]

    def cut(self, count: int) -> None:
        """Closes the popups after the first `count`."""
        while len(self.panels) > count:
            self.panels.pop().destroy()
            n = self.popups.pop()
            if n >= 0:
                lib.fin_window_close(n)
            self.places.pop()
            self.anchors.pop()
            self.beside.pop()

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        for i in range(len(self.panels)):
            panel = self.panels[i]
            if self.popups[i] >= 0:
                continue
            ax, ay, aw, ah = self.anchors[i]
            w, h = panel.wanted() if isinstance(panel, MenuPanel) else panel.min_size
            w = min(w, width)
            h = min(h, height)
            if self.beside[i]:
                px = ax + aw if ax + aw + w <= width or ax < w else ax - w
                py = ay
            else:
                w = max(w, min(aw, width))
                px = ax
                py = ay + ah if ay + ah + h <= height or ay < h else ay - h
            panel.place_at(max(0.0, min(px, width - w)), max(0.0, min(py, height - h)), w, h)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.target is self:
            self.close()
            return True
        if e.kind == "dismiss":
            self.close()
            return True
        active = self.active
        if (e.kind == "key" or e.kind == "confirm") and e.target is self and active is not None:
            return active.ui_event(e)
        return False

    def draw(self, p: Painter) -> None:
        pass

    def on_destroyed(self) -> None:
        for i in range(len(self.popups)):
            if self.popups[i] >= 0:
                self.panels[i].destroy()
                lib.fin_window_close(self.popups[i])
        self.popups = []
        if self in _layers:
            _layers.remove(self)

    def close(self) -> None:
        if not self.alive:
            return
        before = self.before
        self.destroy()
        if before is not None and before.alive:
            before.grab_focus()
        on_closed = self.on_closed
        if on_closed is not None:
            on_closed()


_layers: list[Layer] = []  # the open ones


def _left(window: int) -> None:
    """The user turned to another window or program: a menu in a window of its own goes."""
    for layer in list(_layers):
        if layer.home == window and any(n >= 0 for n in layer.popups):
            layer.close()


left_hooks.append(_left)


def _closed(window: int) -> None:
    """A window is gone, and what was open in it: as if the user had closed that."""
    for layer in list(_layers):
        if layer.home == window:
            layer.close()
    for d in list(_dialogs):
        if d.home == window:
            d.cancel()


closed_hooks.append(_closed)


# ---- menus ----


class MenuItem:
    """A line of a menu: text and what it does; with `items`, a menu of its own."""

    def __init__(
        self,
        text: str,
        on_press: Callable[[], None] | None = None,
        *,
        shortcut: str = "",
        checked: bool = False,
        enabled: bool = True,
        items: "list[MenuItem] | None" = None,
    ) -> None:
        self.text = text
        self.on_press = on_press
        self.shortcut = shortcut
        self.checked = checked
        self.enabled = enabled
        self.items = items

    @property
    def is_separator(self) -> bool:
        return self.text == "-"

    def refresh(self) -> None:
        """Before it shows or runs: an Action asks the program how things are."""

    def run(self) -> bool:
        """Does it, as the user would. False: it is not enabled."""
        self.refresh()
        if not self.enabled:
            return False
        on_press = self.on_press
        if on_press is not None:
            on_press()
        return True


def separator() -> MenuItem:
    """A line between items."""
    return MenuItem("-")


def shortcut_text(keys: str) -> str:
    """Keys such as "ctrl+shift+z" as a menu shows it."""
    return "+".join([k.upper() if len(k) == 1 else k[:1].upper() + k[1:] for k in keys.split("+")])


_key_time: list[float] = [-1.0]  # of the last key a menu took, or of a press that opened a list


def pointer_moved(e: UIEvent) -> bool:
    """Whether an "enter" is of a pointer that moved, not of a menu that came under it: only the
    first may take the place of what the keys chose. (The second has the time of the last move.)"""
    return e.time > _key_time[0]


class MenuLine(Control):
    """An item, as it is shown."""

    def __init__(self, menu: "MenuPanel", item: MenuItem) -> None:
        super().__init__(type_name="MenuItem")
        self.menu = menu
        self.item = item
        setup(self.id, lib.FIN_DISABLED, 0.0 if item.enabled else 1.0)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        w, h = look.measure(self.item.text)
        gap = self.style_number("gap", 8.0)
        mark = look.size + gap
        if self.item.shortcut:
            w += 3.0 * gap + self.text_look("shortcut").width(shortcut_text(self.item.shortcut))
        if self.item.items is not None:
            w += mark
        return w + mark, h

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "enter":
            if pointer_moved(e):
                self.menu.point(self)
            return True
        if e.kind == "down":
            return True
        if e.kind == "up":  # (also of a press that began on the title)
            return True
        if e.kind == "click":
            self.menu.choose(self)
            return True
        return False

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        gap = self.style_number("gap", 8.0)
        mark = look.size + gap
        if self.item.checked:
            s = look.size
            top = y + (h - s) * 0.5
            points = [
                (x + s * 0.1, top + s * 0.5),
                (x + s * 0.38, top + s * 0.78),
                (x + s * 0.88, top + s * 0.22),
            ]
            p.lines(points, 1.6, look.color)
        p.text_box(self.item.text, x + mark, y, max(w - mark, 0.0), h, look)
        if self.item.shortcut:
            p.text_box(
                shortcut_text(self.item.shortcut), x, y, w, h, self.text_look("shortcut"), "right"
            )
        if self.item.items is not None:
            cx = x + w - 4.0
            cy = y + h * 0.5
            p.shape([(cx - 2.0, cy - 4.0), (cx + 3.0, cy), (cx - 2.0, cy + 4.0)], look.color)


class MenuPanel(Control):
    """A menu that is open. It scrolls when the window is too low."""

    def __init__(self, layer: Layer, items: list[MenuItem], level: int) -> None:
        super().__init__(type_name="MenuPanel", layout=1)
        self.layer = layer
        self.level = level
        self.lines: list[MenuLine] = []
        self.current: MenuLine | None = None
        column = VBox()
        self.column = column
        self.view = Scroll(column)
        self.view.focusable = False
        for item in items:
            item.refresh()
            if item.is_separator:
                column.add_child(Separator())
            else:
                line = MenuLine(self, item)
                self.lines.append(line)
                column.add_child(line)
        self.view.set_anchor("full")
        adopt(self.id, self.children, self.view)

    def wanted(self) -> tuple[float, float]:
        """Its size with all its lines. (A Scroll asks for nothing where it can scroll.)"""
        w, h = self.min_size
        return w, h + self.column.min_size[1]

    def point(self, line: MenuLine, open_it: bool = True) -> None:
        """Makes an item the current one; one with items opens them."""
        if self.current is line and self.layer.depth() == self.level + 1 + (
            1 if line.item.items is not None else 0
        ):
            return
        before = self.current
        if before is not None:
            before.set_state("current", False)
        self.current = line
        line.set_state("current", True)
        self.view.reveal(line)
        self.layer.cut(self.level + 1)
        if open_it:
            self.open_items(line)
        self.layer.turn_to(self)  # (not one that was cut)

    def open_items(self, line: MenuLine) -> None:
        items = line.item.items
        if items is not None and line.item.enabled:
            x, y, w, h = self.layer.place_of(self.level, line)
            sub = MenuPanel(self.layer, items, self.level + 1)
            self.layer.put(sub, x, y - 5.0, w, h, True)

    def choose(self, line: MenuLine) -> None:
        if not line.item.enabled:
            return
        if line.item.items is not None:
            self.point(line)
            return
        item = line.item
        self.layer.close()
        item.run()

    def step(self, by: int) -> None:
        n = len(self.lines)
        if n == 0:
            return
        at = -1 if by > 0 else n
        for i in range(n):
            if self.lines[i] is self.current:
                at = i
        for _k in range(n):
            at = (at + by) % n
            if self.lines[at].item.enabled:
                self.point(self.lines[at], False)
                return

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "click" or e.kind == "up":
            return True
        current = self.current
        if e.kind == "confirm" and current is not None:
            self.choose(current)
            return True
        if e.kind == "key":
            _key_time[0] = e.time
            if e.key == "down" or e.key == "up":
                self.step(1 if e.key == "down" else -1)
                return True
            if e.key == "enter" or e.key == "space":
                return False  # (confirm)
            if e.key == "right" and current is not None and current.item.items is not None:
                if self.layer.depth() == self.level + 1:  # (the pointer may have opened them)
                    self.open_items(current)
                if self.layer.depth() == self.level + 1:
                    return True
                panel = self.layer.panel_at(self.level + 1)
                if isinstance(panel, MenuPanel):
                    self.layer.turn_to(panel)
                    panel.step(1)
                return True
            if e.key == "left" and self.level > 0:
                parent = self.layer.panel_at(self.level - 1)
                if isinstance(parent, MenuPanel):
                    self.layer.turn_to(parent)
                self.layer.cut(self.level)
                return True
        return False


def popup_menu(
    items: list[MenuItem],
    owner: Control,
    x: float = 0.0,
    y: float = 0.0,
    on_closed: Callable[[], None] | None = None,
) -> Layer:
    """Opens a menu at a point of a control: popup_menu(items, self, e.x, e.y)."""
    window = max(owner.window, 0)
    wx, wy = owner.to_window(x, y)
    return open_menu(items, window, wx, wy, 0.0, 0.0, on_closed)


def open_menu(
    items: list[MenuItem],
    window: int,
    x: float,
    y: float,
    width: float,
    height: float,
    on_closed: Callable[[], None] | None = None,
) -> Layer:
    layer = Layer(on_closed)
    panel = MenuPanel(layer, items, 0)
    layer.open(window)
    layer.put(panel, x, y, width, height)
    layer.turn_to(panel)
    return layer


class MenuTitle(Control):
    """A word in a MenuBar."""

    def __init__(self, bar: "MenuBar", text: str, items: list[MenuItem]) -> None:
        super().__init__(type_name="MenuTitle")
        self.bar = bar
        self.text = text
        self.items = items
        self.on_open: Callable[[], None] | None = None
        """Before it opens: to set what is checked and enabled."""

    def content_size(self, width: float) -> tuple[float, float]:
        return self.text_look().measure(self.text)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        p.text_box(self.text, x, y, w, h, self.text_look(), "center")

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self.bar.open_title(self)
            return True
        return False


class TitleSpot(Control):
    """Stands over a title while a menu is open: the pointer there opens that title's."""

    def __init__(self, title: MenuTitle, layer: Layer) -> None:
        super().__init__()
        self.title = title
        self.layer = layer

    def draw(self, p: Painter) -> None:
        pass

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "enter":
            title = self.title
            bar = title.bar
            if pointer_moved(e) and bar.opened is not title:
                bar.open_title(title)
            return True
        if e.kind == "down":
            self.layer.close()
            return True
        return False


class MenuLayer(Layer):
    """The open menu of a MenuBar, with the bar's titles still in reach."""

    def __init__(self, bar: "MenuBar", on_closed: Callable[[], None]) -> None:
        super().__init__(on_closed)
        self.bar = bar
        self.spots: list[TitleSpot] = []

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        super().arrange(x, y, width, height)
        for s in self.spots:
            sx, sy, sw, sh = s.title.window_rect
            s.place_at(sx, sy, sw, sh)

    def ui_event(self, e: UIEvent) -> bool:
        if super().ui_event(e):
            return True
        if e.kind == "key" and (e.key == "left" or e.key == "right"):
            self.bar.open_next(1 if e.key == "right" else -1)
            return True
        return False


class MenuBar(HBox):
    """The menus along the top of a window. Its items' shortcuts work while it is there."""

    def __init__(self) -> None:
        super().__init__(gap=0.0)
        self.titles: list[MenuTitle] = []
        self.shortcuts: list[Shortcut] = []
        self.opened: MenuTitle | None = None
        self.layer: Layer | None = None
        give_type(self.id, "MenuBar")
        setup(self.id, lib.FIN_TAKES_POINTER, 1.0)

    def add_menu(
        self, text: str, items: list[MenuItem], on_open: Callable[[], None] | None = None
    ) -> MenuTitle:
        title = MenuTitle(self, text, items)
        title.on_open = on_open
        self.titles.append(title)
        self.add_child(title)
        self._listen(title, items)
        return title

    def _listen(self, title: MenuTitle, items: list[MenuItem]) -> None:
        for item in items:
            more = item.items
            if more is not None:
                self._listen(title, more)
            elif item.shortcut:
                self.shortcuts.append(Shortcut(item.shortcut, _runner(title, item), owner=self))

    def on_destroyed(self) -> None:
        for s in self.shortcuts:
            s.remove()

    def open_title(self, title: MenuTitle) -> None:
        old = self.layer
        if old is not None:
            old.close()
        on_open = title.on_open
        if on_open is not None:
            on_open()
        window = max(self.window, 0)
        layer = MenuLayer(self, self._closed)
        for t in self.titles:
            spot = TitleSpot(t, layer)
            layer.spots.append(spot)
            layer.add_child(spot)
        x, y, w, h = title.window_rect
        panel = MenuPanel(layer, title.items, 0)
        layer.open(window)
        layer.put(panel, x, y, 0.0, h)
        layer.turn_to(panel)
        self.layer = layer
        self.opened = title
        title.set_state("checked", True)

    def open_next(self, by: int) -> None:
        for i in range(len(self.titles)):
            if self.titles[i] is self.opened:
                self.open_title(self.titles[(i + by) % len(self.titles)])
                return

    def _closed(self) -> None:
        opened = self.opened
        if opened is not None and opened.alive:
            opened.set_state("checked", False)
        self.opened = None
        self.layer = None


def _runner(title: MenuTitle, item: MenuItem) -> Callable[[], None]:
    def run() -> None:
        on_open = title.on_open
        if on_open is not None:
            on_open()
        item.run()

    return run


class Dropdown(Control):
    """One of several, chosen from a list that opens."""

    def __init__(
        self, options: list[str], selected: int = 0, on_change: Callable[[int], None] | None = None
    ) -> None:
        super().__init__(type_name="Dropdown")
        self.choices = options
        self.typed = ""  # a text that is none of them, where one may be entered
        self._selected = selected
        self.on_change = on_change
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    @property
    def selected(self) -> int:
        """Which is chosen; -1: none."""
        return self._selected

    @selected.setter
    def selected(self, i: int) -> None:
        """The program's: `on_change` does not hear it."""
        self._selected = i
        self.typed = ""

    @property
    def value(self) -> str:
        """The text of what is chosen, or typed."""
        if self.typed:
            return self.typed
        return self.choices[self.selected] if 0 <= self.selected < len(self.choices) else ""

    def choose(self, i: int) -> None:
        """As the user does it."""
        if i != self.selected and 0 <= i < len(self.choices):
            self.selected = i
            on_change = self.on_change
            if on_change is not None:
                on_change(i)

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        w = 0.0
        for o in self.choices:
            w = max(w, look.width(o))
        return w + look.size * 1.5, look.line_height

    def open(self) -> None:
        items: list[MenuItem] = []
        for i in range(len(self.choices)):
            items.append(MenuItem(self.choices[i], _chooser(self, i), checked=i == self.selected))
        x, y, w, h = self.window_rect
        layer = open_menu(items, max(self.window, 0), x, y, w, h + 2.0)
        panel = layer.panels[0]
        if isinstance(panel, MenuPanel) and 0 <= self.selected < len(panel.lines):
            panel.point(panel.lines[self.selected])

    def ui_event(self, e: UIEvent) -> bool:
        if (e.kind == "down" and e.button == "left") or e.kind == "confirm":
            _key_time[0] = e.time  # (what is chosen stays marked until the pointer moves)
            self.open()
            return True
        if e.kind == "key" and (e.key == "up" or e.key == "down"):
            self.choose(self.selected + (1 if e.key == "down" else -1))
            return True
        return e.kind == "click" or e.kind == "up"

    def draw(self, p: Painter) -> None:
        super().draw(p)
        x, y, w, h = self.content_rect
        look = self.text_look()
        s = look.size
        p.text_box(self.value, x, y, max(w - s * 1.2, 0.0), h, look, overflow="ellipsis")
        cx = x + w - s * 0.4
        cy = y + h * 0.5
        points = [(cx - s * 0.3, cy - s * 0.15), (cx + s * 0.3, cy - s * 0.15), (cx, cy + s * 0.2)]
        p.shape(points, self.style_color("background", look.color, "marker"))


def _chooser(box: Dropdown, i: int) -> Callable[[], None]:
    def run() -> None:
        box.choose(i)

    return run


# ---- dialogs ----


class Dialog(Control):
    """A box over the window, with the rest shaded until `close`. What it shows goes into `body`,
    its buttons into `buttons`."""

    def __init__(self, title: str = "", *, on_cancel: Callable[[], None] | None = None) -> None:
        super().__init__(type_name="Shade", layout=1)
        self.on_cancel = on_cancel
        self.before: Control | None = None
        self.home = -1  # the window it was opened in
        self.box = Panel()
        self.body = VBox(gap=12.0)
        self.buttons = HBox(gap=8.0, justify="end")
        self.box.set_type("Dialog")
        column = VBox(gap=16.0)
        if title:
            heading = Label(title)
            heading.set_type("Heading")
            column.add_child(heading)
        column.add(self.body, self.buttons)
        self.box.add_child(column.options(anchor="full"))
        middle = Center().options(anchor="full")
        middle.add_child(self.box)
        adopt(self.id, self.children, middle)
        setup(self.id, lib.FIN_ANCHOR, 0.0, 0.0, 1.0, 1.0)
        setup(self.id, lib.FIN_MODAL, 1.0)
        setup(self.id, lib.FIN_Z, float(Z_DIALOG))

    def open(self, window: Window | None = None) -> None:
        n = window.number if window is not None else 0
        self.before = controls.get(lib.fin_focused(n))
        self.home = n
        self.show_in(n)
        _dialogs.append(self)
        lib.fin_focus_next(n, 0)

    def on_destroyed(self) -> None:
        if self in _dialogs:
            _dialogs.remove(self)

    def cancel(self) -> None:
        """Closes it as Escape does."""
        if not self.alive:
            return
        self.close()
        on_cancel = self.on_cancel
        if on_cancel is not None:
            on_cancel()

    def close(self) -> None:
        if not self.alive:
            return
        before = self.before
        self.destroy()
        if before is not None and before.alive:
            before.grab_focus()

    def add_button(
        self, text: str, action: Callable[[], None] | None = None, *, primary: bool = False
    ) -> Button:
        """A button that closes the dialog, then does something."""

        def press() -> None:
            self.close()
            if action is not None:
                action()

        b = Button(text, press, classes="primary" if primary else "")
        b.options(min_width=80.0)
        self.buttons.add_child(b)
        return b

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "dismiss":
            self.cancel()
            return True
        return e.kind == "down"


_dialogs: list[Dialog] = []  # the open ones


def message(
    text: str,
    title: str = "",
    buttons: list[str] | None = None,
    on_answer: Callable[[int], None] | None = None,
    window: Window | None = None,
) -> Dialog:
    """Says or asks something. `on_answer` gets the button's place, or -1 for Escape, or when the
    window is closed."""

    def cancelled() -> None:
        if on_answer is not None:
            on_answer(-1)

    d = Dialog(title, on_cancel=cancelled)
    said = Label(text)
    d.body.add_child(said)
    whole = said.content_size(-1.0)[0]
    said.wrap = True
    said.options(min_width=min(whole + 1.0, 320.0))
    names = buttons if buttons is not None else ["OK"]
    for i in range(len(names)):
        d.add_button(names[i], _answer(on_answer, i), primary=i == len(names) - 1)
    d.open(window)
    d.buttons.children[-1].grab_focus()
    return d


def _answer(on_answer: Callable[[int], None] | None, i: int) -> Callable[[], None]:
    def run() -> None:
        if on_answer is not None:
            on_answer(i)

    return run


# ---- toasts and tooltips ----


def toast(text: str, seconds: float = 2.5, window: Window | None = None) -> Control:
    """A line at the bottom of the window that goes by itself."""
    n = window.number if window is not None else 0
    root = Center().options(anchor="bottom_wide", z_index=Z_TOAST)
    root.set_offset(0.0, -64.0, 0.0, -16.0)
    box = Panel()
    box.set_type("Tooltip")
    box.takes_mouse = False
    box.add_child(Label(text).options(anchor="full"))
    root.add_child(box)
    root.show_in(n)
    after(seconds, root.destroy)
    return root


class Tips:
    """The tooltip that shows, or is about to."""

    def __init__(self) -> None:
        self.owner: Control | None = None
        self.shown: Control | None = None
        self.timer: Timer | None = None


_tips: list[Tips] = [Tips()]


def _hide_tip(t: Tips) -> None:
    timer = t.timer
    if timer is not None:
        timer.stop()
        t.timer = None
    shown = t.shown
    if shown is not None:
        shown.destroy()
        t.shown = None


def _show_tip() -> None:
    t = _tips[0]
    owner = t.owner
    t.timer = None
    if owner is None or not owner.alive or owner.window < 0 or owner.held:
        return
    layer = TipLayer()
    box = Panel()
    box.set_type("Tooltip")
    box.takes_mouse = False
    box.add_child(Label(owner.tooltip).options(anchor="full"))
    x, y, w, h = owner.window_rect
    layer.show_in(owner.window)
    layer.put(box, x, y, 0.0, h + 6.0)
    t.shown = layer


class TipLayer(Layer):
    def __init__(self) -> None:
        super().__init__()
        setup(self.id, lib.FIN_MODAL, 0.0)
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_FOCUSABLE, 0.0)
        setup(self.id, lib.FIN_Z, float(Z_TIP))


def follow_tips() -> None:
    """Before each frame: the tooltip of what is under the mouse, after a moment."""
    t = _tips[0]
    c: Control | None = controls.get(lib.fin_hovered(0))
    while c is not None and not c.tooltip:
        c = c.parent
    if c is not None and c.held:
        _hide_tip(t)
    if c is t.owner:
        return
    quick = t.shown is not None
    _hide_tip(t)
    t.owner = c
    if c is not None:
        t.timer = after(0.1 if quick else 0.5, _show_tip)


hooks.append(follow_tips)


def _ended() -> None:
    _layers.clear()
    _dialogs.clear()
    _tips[0] = Tips()
    _key_time[0] = -1.0  # (another program's clock starts anew)


end_hooks.append(_ended)
