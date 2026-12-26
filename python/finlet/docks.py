"""Panels that the user moves: docked along the edges, stacked as tabs, floating, or in windows.

docks = ui.DockSpace(canvas).options(anchor="full")
colors = docks.dock(ui.DockPanel("Colors", ui.ColorPicker()), "right")
docks.dock(ui.DockPanel("Layers", layers), "right")  # below it
docks.tab(ui.DockPanel("Brushes", brushes), colors)  # behind it, as a tab
"""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.app import Window, after, closed_hooks, end_hooks
from finlet.control import (
    CALL_ARRANGE,
    CALL_CAPTURE,
    CALL_USUAL,
    CUSTOM,
    Control,
    Painter,
    UIEvent,
    adopt,
    give_state,
    no_calls,
    setup,
)
from finlet.panes import TabPage, draw_divider, draw_tabs, tab_at, tab_spots

SIDES: Final = ("left", "right", "top", "bottom")
EDGE: Final = 36.0  # how near an edge of the space a panel docks there
LEAST: Final = 48.0  # what a docked panel keeps of its length
LIGHTEST: Final = 0.0001  # the least weight of a stack that a saved layout can say
GRIP: Final = 14.0
Z_FLOAT: Final = 10
Z_TARGET: Final = 1000
REACH: Final = 60.0  # what stays in reach of a stack that is put too far out

Box = tuple[float, float, float, float]


def side_index(side: str) -> int:
    for i in range(len(SIDES)):
        if SIDES[i] == side:
            return i
    raise ValueError(f"a side is left, right, top or bottom, not {side!r}")


def between(here: int, there: int, x: float, y: float) -> tuple[bool, float, float]:
    """A point of one window in another's space; False: nobody knows."""
    if here == there:
        return True, x, y
    at = ffi.new("fin_vec2 *")
    at.x = x
    at.y = y
    if lib.fin_window_map(here, there, at) == 0:
        return False, x, y
    ox: float = at.x
    oy: float = at.y
    return True, ox, oy


def within(x: float, y: float, b: Box) -> bool:
    return b[0] <= x < b[0] + b[2] and b[1] <= y < b[1] + b[3]


class DockPanel(TabPage):
    """A panel of a DockSpace: a title and what it shows.

    `key` names it in a saved layout (the title, when it is not given). `closable` gives its tab a
    cross; `DockSpace.show` brings a closed panel back where it was.
    """

    def __init__(
        self, title: str, content: Control | None = None, *, key: str = "", closable: bool = False
    ) -> None:
        super().__init__(title, content)
        self.key = key if key else title
        self.space: DockSpace | None = None
        self.home = 0  # the side it was last docked at
        if "\n" in self.key or "\r" in self.key:
            raise ValueError("a panel's key is one line")
        if closable:
            self.on_close = lambda: self.close()
        if type(self) is DockPanel:
            no_calls(self.id)

    def close(self) -> None:
        """Hides it, as its cross does."""
        space = self.space
        if space is not None:
            space.close(self)
            space.changed()


class DockGrip(Control):
    """The corner that resizes a floating stack."""

    def __init__(self, stack: "DockStack") -> None:
        super().__init__(type_name="DockGrip")
        self.stack = stack
        self.grab_x = 0.0
        self.grab_y = 0.0
        self.set_cursor("resize_nwse")
        self.z_index = 1

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self.grab_x = e.x
            self.grab_y = e.y
            return True
        if e.kind == "drag" and e.button == "left":
            self.stack.stretch(e.x - self.grab_x, e.y - self.grab_y)
            return True
        if e.kind == "up":
            self.stack.space.changed()
            return True
        return e.kind == "drag_start" or e.kind == "click"

    def draw(self, p: Painter) -> None:
        ink = self.stack.style_color("border_color")
        for i in range(2):
            by = 4.0 + 4.0 * float(i)
            p.line(GRIP - 3.0, GRIP - 3.0 - by, GRIP - 3.0 - by, GRIP - 3.0, 1.0, ink)


class DockStack(Control):
    """Panels in one place, one shown at a time, by the tabs on top. A DockSpace makes them."""

    def __init__(self, space: "DockSpace") -> None:
        super().__init__(
            type_name="DockStack", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE | CALL_CAPTURE
        )
        self.space = space
        self.pages: list[TabPage] = []
        self.selected = 0
        self.weight = 1.0
        self.collapsed = False
        self.floating = False
        self.box: Box = (0.0, 0.0, 0.0, 0.0)  # of a floating one, in the space
        self.held_tab = -1
        self.moving = False
        self.grab_x = 0.0
        self.grab_y = 0.0
        self.pulled_x = 0.0  # where the pointer is that moves it, in the space
        self.pulled_y = 0.0
        self.own: Window | None = None  # the window that it fills
        self.carried: DockPanel | None = None  # the one that the pointer takes out of that window
        self.grip: DockGrip | None = None
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)
        setup(self.id, lib.FIN_CLIPS, 1.0)

    @property
    def panels(self) -> list[DockPanel]:
        return [p for p in self.pages if isinstance(p, DockPanel)]

    @property
    def top(self) -> float:
        """The height of its tabs."""
        return self.style_number("tab_height", 28.0)

    def put(self, panel: DockPanel) -> None:
        self.pages.append(panel)
        self.add_child(panel)
        self.choose(len(self.pages) - 1)

    def take(self, panel: DockPanel) -> None:
        i = self.pages.index(panel)
        self.pages.pop(i)
        panel.remove()
        if self.selected > i or self.selected >= len(self.pages):
            self.selected = max(self.selected - 1, 0)
        self.refresh()

    def choose(self, i: int) -> None:
        if 0 <= i < len(self.pages):
            self.selected = i
            self.refresh()

    def refresh(self) -> None:
        for i in range(len(self.pages)):
            self.pages[i].visible = i == self.selected and not self.collapsed
        grip = self.grip
        if grip is not None:
            grip.visible = self.floating and not self.collapsed
        own = self.own
        if own is not None and self.selected < len(self.pages):
            own.title = self.pages[self.selected].title
        self.mark_layout()

    def set_floating(self, on: bool) -> None:
        self.floating = on
        give_state(self.id, "floating", on)
        if on and self.grip is None:
            grip = DockGrip(self)
            self.grip = grip
            self.add_child(grip)
        self.refresh()

    def set_collapsed(self, on: bool) -> None:
        self.collapsed = on and self.own is None
        self.refresh()
        self.space.mark_layout()

    def content_size(self, width: float) -> tuple[float, float]:
        w = 60.0
        h = 0.0
        if not self.collapsed:
            for page in self.pages:
                pw, ph = page.min_size
                w = max(w, pw)
                h = max(h, ph)
        return w, h + self.top

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        top = self.top
        for page in self.pages:
            page.place_at(x, y + top, width, max(height - top, 0.0))
        grip = self.grip
        if grip is not None:
            grip.place_at(x + width - GRIP, y + height - GRIP, GRIP, GRIP)

    def tab_places(self) -> list[tuple[float, float]]:
        """Each tab's x and width."""
        return tab_spots(self, self.pages, max(self.width - 22.0, 0.0))

    def stretch(self, by_x: float, by_y: float) -> None:
        x, y, w, h = self.box
        least_w, least_h = self.min_size
        self.box = (x, y, max(w + by_x, least_w), max(h + by_y, least_h, self.top + LEAST))
        self.space.mark_layout()

    def ui_event_capture(self, e: UIEvent) -> bool:
        if e.kind == "down" and (self.floating or self.own is not None):
            self.space.bring_to_front(self)
        return False

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "key" and self.focused:
            if e.key == "left" or e.key == "right":
                self.choose(self.selected + (1 if e.key == "right" else -1))
                return True
            if e.key == "enter" or e.key == "space":
                self.set_collapsed(not self.collapsed)
                self.space.changed()
                return True
            return False
        if e.kind == "up" and self.moving:
            self.moving = False
            self.space.drop(self)
            return True
        if e.kind == "cancel" and self.moving:
            self.moving = False
            self.space.stop_aiming()  # (it floats where it is)
            if self.own is None:
                self.space.changed()
            return True
        if (e.kind == "drag" or e.kind == "move") and self.moving:
            x, y = self.space.point_from(self, e.x, e.y)
            if self.own is None:
                self.space.move(self, x, y)
            else:
                self.space.carry(self, x, y)
            return True
        if e.target is not self:
            return False
        if e.kind == "down":
            if e.y >= self.top or e.button != "left":
                return e.y < self.top
            self.held_tab = tab_at(self.tab_places(), e.x)
            self.grab_x = e.x
            self.grab_y = e.y
            self.choose(self.held_tab)
            return True
        if e.kind == "drag_start" and e.button == "left":
            self.start_move(e)
            return True
        if e.kind == "click":
            self.click(e)
            return True
        return e.kind == "drag" or e.kind == "up"

    def start_move(self, e: UIEvent) -> None:
        """The pointer pulls at a tab, or at the strip beside them."""
        x, y = self.space.point_from(self, e.x, e.y)
        if self.own is not None:
            whole = self.held_tab < 0 or len(self.pages) == 1
            self.carried = None if whole else self.panels[self.held_tab]
            self.moving = True
            self.space.carry(self, x, y)
        elif self.floating and (self.held_tab < 0 or len(self.pages) == 1):
            self.moving = True
            self.space.move(self, x, y)
        elif self.held_tab >= 0:
            self.space.tear(self, self.panels[self.held_tab], x, y, e.pointer)

    def click(self, e: UIEvent) -> None:
        if e.y >= self.top:
            return
        spots = self.tab_places()
        i = tab_at(spots, e.x)
        if i < 0:
            if self.own is not None:
                return  # (its window has its own buttons)
            if (e.x >= self.width - 22.0 and e.button == "left") or e.clicks == 2:
                self.set_collapsed(not self.collapsed)
                self.space.changed()
            return
        on_close = self.pages[i].on_close
        if on_close is not None and (
            e.button == "middle" or (e.button == "left" and e.x >= spots[i][0] + spots[i][1] - 22.0)
        ):
            on_close()

    def draw(self, p: Painter) -> None:
        w = self.width
        top = self.top
        p.box(self, "", 0.0, 0.0, w, self.height)
        draw_tabs(self, self.pages, self.selected, top, max(self.width - 22.0, 0.0))
        ink = self.text_look("tab").color
        x = w - 13.0
        y = top * 0.5
        d = 2.0 if self.collapsed else -2.0  # it points down when a click opens it
        if self.own is None:
            p.lines([(x - 4.0, y - d), (x, y + d), (x + 4.0, y - d)], 1.3, ink)
        elif self.space.target_stack is self:
            p.box(self.space.mark, "", 0.0, 0.0, w, top)
        if self.focused:
            p.focus_ring(self, 0.0, 0.0, w, top)


class DockLine(Control):
    """Between a side and the middle (`index` -1), or after a stack of a side."""

    def __init__(self, space: "DockSpace", side: int, index: int) -> None:
        super().__init__(type_name="Split")
        self.space = space
        self.side = side
        self.index = index
        self.grab = 0.0
        self.upright = (side < 2) == (index < 0)
        self.set_cursor("resize_ew" if self.upright else "resize_ns")

    def ui_event(self, e: UIEvent) -> bool:
        at = e.x if self.upright else e.y
        if e.kind == "down" and e.button == "left":
            self.grab = at
            return True
        if e.kind == "drag" and e.button == "left":
            self.space.drag_line(self, at - self.grab)
            return True
        if e.kind == "up":
            self.space.changed()
            return True
        return e.kind == "drag_start" or e.kind == "click"

    def draw(self, p: Painter) -> None:
        draw_divider(self, self.upright)


class DockTarget(Control):
    """Shows where what is moved would go."""

    def __init__(self) -> None:
        super().__init__(type_name="DockTarget")
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        setup(self.id, lib.FIN_VISIBLE, 0.0)
        setup(self.id, lib.FIN_Z, float(Z_TARGET))


class DockSpace(Control):
    """An area with panels docked along its edges and floating over it, and in the middle what
    they leave free: `center`.

    The user drags a tab to move its panel: beside another stack, into it as a tab, to an edge, or
    anywhere to float. Let go of outside the window, it gets a window of its own (not with
    `windows` off, nor where the system or an engine has no such windows); its tab brings it back,
    and so does that window's close button, which closes a panel that can be closed. `on_change` is told after each change the user made; `save_layout` and
    `load_layout` keep the arrangement as text.
    """

    def __init__(self, center: Control | None = None) -> None:
        super().__init__(type_name="DockSpace", layout=CUSTOM, calls=CALL_USUAL | CALL_ARRANGE)
        self.center = center
        self.sides: list[list[DockStack]] = [[], [], [], []]
        self.sizes: list[float] = [220.0, 220.0, 160.0, 160.0]
        self.floats: list[DockStack] = []  # the front one last
        self.outside: list[DockStack] = []  # in windows of their own, the front one last
        self.closed: list[DockPanel] = []
        self.windows = True
        self.lines: list[DockLine] = []
        self.on_change: Callable[[], None] | None = None
        self.target_kind = ""  # "", "tab" or "side"
        self.target_stack: DockStack | None = None
        self.target_side = 0
        self.target_index = 0
        self.target_box: Box = (0.0, 0.0, 0.0, 0.0)
        self.middle: Box = (0.0, 0.0, 0.0, 0.0)
        self.mark = DockTarget()
        setup(self.id, lib.FIN_TAKES_POINTER, 0.0)
        adopt(self.id, self.children, self.mark)
        if center is not None:
            adopt(self.id, self.children, center)

    # ---- for the program ----

    @property
    def stacks(self) -> list[DockStack]:
        """All of them: side by side, the floating ones, those in windows; the front one last."""
        out: list[DockStack] = []
        for side in self.sides:
            out.extend(side)
        out.extend(self.floats)
        out.extend(self.outside)
        return out

    @property
    def panels(self) -> list[DockPanel]:
        """Those that show and those that are closed."""
        out: list[DockPanel] = []
        for s in self.stacks:
            out.extend(s.panels)
        out.extend(self.closed)
        return out

    def find(self, key: str) -> DockPanel | None:
        for p in self.panels:
            if p.key == key:
                return p
        return None

    def stack_of(self, panel: DockPanel) -> DockStack | None:
        """The stack it is in; None when it is closed."""
        for s in self.stacks:
            for p in s.panels:
                if p is panel:
                    return s
        return None

    def dock(self, panel: DockPanel, side: str = "left", index: int = -1) -> DockPanel:
        """Puts a panel in a stack of its own at a side, last or before the one at `index`."""
        self._dock(panel, side_index(side), index)
        return panel

    def _dock(self, panel: DockPanel, side: int, index: int) -> None:
        stack = self._stack_for(panel)
        panel.home = side
        column = self.sides[side]
        column.insert(index if 0 <= index < len(column) else len(column), stack)
        self._rebuild()

    def tab(self, panel: DockPanel, beside: DockPanel) -> DockPanel:
        """Puts a panel into the stack of another, as a tab."""
        stack = self.stack_of(beside)
        if stack is None or panel is beside:
            raise ValueError("there is no such stack to put it in")
        self._lift(panel)
        panel.home = beside.home
        stack.put(panel)
        self._rebuild()
        return panel

    def float_panel(
        self, panel: DockPanel, x: float, y: float, width: float = 240.0, height: float = 200.0
    ) -> DockPanel:
        """Puts a panel in a stack of its own over the rest, at a place in the space."""
        stack = self._stack_for(panel)
        stack.box = (x, y, width, height)
        self.floats.append(stack)
        stack.set_floating(True)
        self._rebuild()
        return panel

    def detach(
        self, panel: DockPanel, x: float, y: float, width: float = 240.0, height: float = 200.0
    ) -> DockPanel:
        """Gives a panel a window of its own, at a place from the corner of the space's window. It
        floats where there can be none, and until the space is in a window."""
        left, top = self.from_window(x, y)
        self.float_panel(panel, left, top, width, height)
        stack = self.stack_of(panel)
        if stack is not None:
            self._put_out(stack, x, y, width, height)
        return panel

    def close(self, panel: DockPanel) -> None:
        """Hides a panel, until `show`."""
        if self.stack_of(panel) is not None:
            self._lift(panel)
            self.closed.append(panel)
            self._rebuild()

    def show(self, panel: DockPanel) -> None:
        """Brings a panel to the front of its stack, back when it was closed."""
        stack = self.stack_of(panel)
        if stack is None:
            self._dock(panel, panel.home, -1)
            return
        stack.choose(stack.panels.index(panel))
        if stack.collapsed:
            stack.set_collapsed(False)
        self.bring_to_front(stack)
        own = stack.own
        if own is not None:
            own.raise_up()

    def side_size(self, side: str) -> float:
        """The width of the left or right side, the height of the top or bottom one."""
        return self.sizes[side_index(side)]

    def set_side_size(self, side: str, size: float) -> None:
        self.sizes[side_index(side)] = max(size, LEAST)
        self.mark_layout()

    # ---- a layout as text ----

    def save_layout(self) -> str:
        """The arrangement, a line for each thing; panels by their keys."""
        out = ["docks 1"]
        for i in range(len(SIDES)):
            out.append(f"size {SIDES[i]} {self.sizes[i]:.1f}")
        for i in range(len(SIDES)):
            for s in self.sides[i]:
                folded = 1 if s.collapsed else 0
                out.append(f"stack {SIDES[i]} {folded} {s.selected} {max(s.weight, LIGHTEST):.4f}")
                out.extend([f"panel {p.key}" for p in s.panels])
        for s in self.floats:
            x, y, w, h = s.box
            folded = 1 if s.collapsed else 0
            out.append(f"float {folded} {s.selected} {x:.1f} {y:.1f} {w:.1f} {h:.1f}")
            out.extend([f"panel {p.key}" for p in s.panels])
        for s in self.outside:
            x, y, w, h = self._window_box(s)
            out.append(f"window 0 {s.selected} {x:.1f} {y:.1f} {w:.1f} {h:.1f}")
            out.extend([f"panel {p.key}" for p in s.panels])
        out.extend([f"closed {SIDES[p.home]} {p.key}" for p in self.closed])
        return "\n".join(out) + "\n"

    def load_layout(self, text: str) -> bool:
        """Arranges the panels as they were saved. False, and nothing changed: that is no layout.

        Panels that the text does not name are closed; names without a panel are passed over.
        Panels with the same key take their places in turn. Before the space is in a window, those
        with windows of their own get them with the next frame.
        """
        made = read_layout(text)
        if made is None:
            return False
        known: dict[str, list[DockPanel]] = {}
        for p in self.panels:
            known.setdefault(p.key, []).append(p)
        for p in self.panels:
            if self.stack_of(p) is not None:
                self._lift(p)
                self.closed.append(p)
        for i in range(len(self.sizes)):
            if made.sizes[i] >= LEAST:
                self.sizes[i] = made.sizes[i]
        waiting: list[DockStack] = []
        for spot in made.spots:
            stack: DockStack | None = None
            for key in spot.keys:
                same = known.get(key)
                if same is None or not same:
                    continue
                panel = same.pop(0)
                if spot.side >= 0:
                    panel.home = spot.side
                if stack is None:
                    stack = self._stack_for(panel)
                else:
                    self._lift(panel)
                    stack.put(panel)
            if stack is None:
                continue
            stack.weight = spot.weight
            stack.box = spot.box
            if spot.side >= 0:
                self.sides[spot.side].append(stack)
            else:
                self.floats.append(stack)
                stack.set_floating(True)
                if spot.window:
                    waiting.append(stack)
            stack.choose(min(spot.selected, len(stack.pages) - 1))
            stack.set_collapsed(spot.collapsed)
        for key, side in made.closed:
            same = known.get(key)
            if same is not None and same:
                same.pop(0).home = side
        self._rebuild()
        if self.window >= 0:
            self._put_all_out(waiting)
        elif waiting:
            after(0.0, lambda: self._put_all_out(waiting))
        return True

    # ---- how it is kept ----

    def _lift(self, panel: DockPanel) -> None:
        """Takes a panel out of where it is; an empty stack goes."""
        if panel in self.closed:
            self.closed.remove(panel)
        panel.space = self
        stack = self.stack_of(panel)
        if stack is None:
            return
        stack.take(panel)
        if not stack.pages:
            for column in self.sides:
                if stack in column:
                    column.remove(stack)
            if stack in self.floats:
                self.floats.remove(stack)
            if stack.moving or self.target_stack is stack:
                self.stop_aiming()
            own = stack.own
            if own is not None:
                self._forget_window(stack)
                stack.destroy()
                own.close()
            else:
                stack.destroy()

    def _stack_for(self, panel: DockPanel) -> DockStack:
        self._lift(panel)
        stack = DockStack(self)
        self.add_child(stack)
        stack.put(panel)
        return stack

    # ---- windows ----

    def _put_out(self, stack: DockStack, x: float, y: float, w: float, h: float) -> bool:
        """Gives a floating stack a window, at that place of the space's. Whether it could."""
        here = self.window
        if not self.windows or here < 0 or lib.fin_can_place() == 0:
            return False
        title = stack.pages[stack.selected].title
        n: int = lib.fin_window_open(title.encode(), x, y, w, h, here, lib.FIN_WINDOW_TOOL)
        if n == 0:
            return False
        lib.fin_window_place(n, x, y, w, h)  # (what is inside it, not its title bar)
        self._keep_in_reach(n, here, x, y, w, h)
        own = Window(n, title)
        self.floats.remove(stack)
        self.outside.append(stack)
        stack.remove()
        stack.z_index = 0
        stack.own = own
        stack.collapsed = False
        stack.set_floating(False)
        own.root.add_child(stack)
        stack.set_anchor("full")
        _outside.append(stack)
        own.on_close = lambda: self._window_closes(stack)
        self._rebuild()
        return True

    def _put_all_out(self, stacks: list[DockStack]) -> None:
        for s in stacks:
            if s.alive and s in self.floats:
                x, y, w, h = s.box
                self._put_out(s, x, y, w, h)

    def _keep_in_reach(self, n: int, here: int, x: float, y: float, w: float, h: float) -> None:
        """A window that would open beside the screen (it was saved with another one) moves in."""
        area = lib.fin_window_work_area(n)
        ax: float = area.a
        ay: float = area.b
        aw: float = area.c
        ah: float = area.d
        by_x = max(ax + REACH - w, 0.0) + min(ax + aw - REACH, 0.0)
        by_y = max(ay + REACH * 0.5, 0.0) + min(ay + ah - REACH, 0.0)
        if by_x == 0.0 and by_y == 0.0:
            return
        known, px, py = between(n, here, by_x, by_y)
        if known:
            lib.fin_window_place(n, px, py, w, h)
        else:
            lib.fin_window_place(n, x + by_x, y + by_y, w, h)

    def _window_box(self, stack: DockStack) -> Box:
        """Where its window is, from the corner of the space's."""
        own = stack.own
        if own is None:
            return stack.box
        w, h = own.size
        known, x, y = between(own.number, max(self.window, 0), 0.0, 0.0)
        return (x, y, w, h) if known else (stack.box[0], stack.box[1], w, h)

    def _window_closes(self, stack: DockStack) -> bool:
        """The user closes a stack's window. Its panels that cannot be closed go back."""
        self.take_back(stack)
        self.changed()
        return False

    def take_back(self, stack: DockStack) -> None:
        """Out of its window: its panels are closed, or docked when they cannot be."""
        for p in stack.panels:
            if p.on_close is not None:
                self.close(p)
            else:
                self._dock(p, p.home, -1)

    def _forget_window(self, stack: DockStack) -> None:
        stack.own = None
        if stack in self.outside:
            self.outside.remove(stack)
        if stack in _outside:
            _outside.remove(stack)

    def on_destroyed(self) -> None:
        for s in list(self.outside):
            own = s.own
            self._forget_window(s)
            if own is not None:
                own.close()

    def _rebuild(self) -> None:
        """The lines between the stacks, and what is over what."""
        for old in self.lines:
            old.destroy()
        self.lines = []
        for i in range(len(self.sides)):
            for k in range(len(self.sides[i])):
                self._add_line(i, k - 1)
        for k in range(len(self.floats)):
            self.floats[k].z_index = Z_FLOAT + k
        self.mark_layout()

    def _add_line(self, side: int, index: int) -> None:
        line = DockLine(self, side, index)
        self.lines.append(line)
        self.add_child(line)

    def bring_to_front(self, stack: DockStack) -> None:
        if stack in self.outside:
            self.outside.remove(stack)
            self.outside.append(stack)
        if stack in self.floats and self.floats[-1] is not stack:
            self.floats.remove(stack)
            self.floats.append(stack)
            for k in range(len(self.floats)):
                self.floats[k].z_index = Z_FLOAT + k

    def changed(self) -> None:
        """The user changed something."""
        on_change = self.on_change
        if on_change is not None:
            on_change()

    # ---- moving by the pointer ----

    def point_from(self, inside: Control, x: float, y: float) -> tuple[float, float]:
        wx, wy = inside.to_window(x, y)
        _, wx, wy = between(max(inside.window, 0), max(self.window, 0), wx, wy)
        return self.from_window(wx, wy)

    def tear(self, stack: DockStack, panel: DockPanel, x: float, y: float, pointer: int) -> None:
        """Pulls a panel off its stack; it floats, and the pointer holds it."""
        width = max(stack.width, 160.0)
        height = max(min(stack.height, 320.0), 120.0)
        top = stack.top
        self.float_panel(panel, x - 40.0, y - top * 0.5, width, height)
        made = self.stack_of(panel)
        if made is None:
            return
        made.moving = made.capture_pointer(pointer)
        made.grab_x = 40.0
        made.grab_y = top * 0.5
        self.move(made, x, y)

    def move(self, stack: DockStack, x: float, y: float) -> None:
        """A floating stack follows the pointer, which is there in the space."""
        box = stack.box
        stack.box = (x - stack.grab_x, y - stack.grab_y, box[2], box[3])
        self.carry(stack, x, y)

    def carry(self, stack: DockStack, x: float, y: float) -> None:
        """The pointer holds a stack, and shows where it would go."""
        stack.pulled_x = x
        stack.pulled_y = y
        self.aim(stack, x, y)
        into = self.target_stack
        self.mark.visible = self.target_kind != "" and (into is None or into.own is None)
        self.mark_layout()

    def _over_window(self, x: float, y: float) -> bool:
        """Whether a point of the space is over its window."""
        size = lib.fin_window_size(max(self.window, 0))
        w: float = size.x
        h: float = size.y
        wx, wy = self.to_window(x, y)
        return within(wx, wy, (0.0, 0.0, w, h))

    def _in_own_window(self, stack: DockStack, x: float, y: float) -> tuple[bool, float]:
        """Whether a point of the space is in a stack's window, and how far down."""
        own = stack.own
        if own is None:
            return False, 0.0
        wx, wy = self.to_window(x, y)
        known, ox, oy = between(max(self.window, 0), own.number, wx, wy)
        w, h = own.size
        return known and within(ox, oy, (0.0, 0.0, w, h)), oy

    def _aim_tab(self, stack: DockStack) -> None:
        self.target_kind = "tab"
        self.target_stack = stack
        self.target_box = stack.rect

    def _aim_side(self, side: int, index: int, box: Box) -> None:
        self.target_kind = "side"
        self.target_side = side
        self.target_index = index
        self.target_box = box

    def aim(self, moving: DockStack, x: float, y: float) -> None:
        """Finds where a stack let go of there would dock."""
        self.target_kind = ""
        self.target_stack = None
        if self._in_own_window(moving, x, y)[0]:
            return  # (its window moves)
        for k in range(len(self.outside) - 1, -1, -1):
            s = self.outside[k]
            over, down_by = self._in_own_window(s, x, y)
            if s is not moving and over:
                if down_by < s.top:
                    self._aim_tab(s)
                return
        for k in range(len(self.floats) - 1, -1, -1):
            s = self.floats[k]
            if s is not moving and within(x, y, s.rect):
                if y < s.y + s.top:
                    self._aim_tab(s)
                return
        for side in range(len(self.sides)):
            for k in range(len(self.sides[side])):
                s = self.sides[side][k]
                bx, by, bw, bh = s.rect
                if not within(x, y, s.rect):
                    continue
                across = (x - bx) / max(bw, 1.0)
                down = (y - by) / max(bh, 1.0)
                if y < by + s.top or (0.3 <= across <= 0.7 and 0.3 <= down <= 0.7):
                    self._aim_tab(s)
                elif side < 2:
                    low = down > 0.5
                    half = (bx, by + bh * 0.5 if low else by, bw, bh * 0.5)
                    self._aim_side(side, k + 1 if low else k, half)
                else:
                    far = across > 0.5
                    half = (bx + bw * 0.5 if far else bx, by, bw * 0.5, bh)
                    self._aim_side(side, k + 1 if far else k, half)
                return
        w, h = self.width, self.height
        mx, my, mw, mh = self.middle
        if not within(x, y, (0.0, 0.0, w, h)):
            return
        if x < EDGE:
            self._aim_side(0, len(self.sides[0]), (0.0, 0.0, self.sizes[0], h))
        elif x >= w - EDGE:
            self._aim_side(1, len(self.sides[1]), (w - self.sizes[1], 0.0, self.sizes[1], h))
        elif y < EDGE:
            self._aim_side(2, len(self.sides[2]), (mx, 0.0, mw, self.sizes[2]))
        elif y >= h - EDGE:
            self._aim_side(3, len(self.sides[3]), (mx, h - self.sizes[3], mw, self.sizes[3]))

    def stop_aiming(self) -> None:
        self.target_kind = ""
        self.target_stack = None
        self.mark.visible = False

    def drop(self, stack: DockStack) -> None:
        """The pointer let go of a floating stack."""
        kind = self.target_kind
        into = self.target_stack
        self.stop_aiming()
        if stack.own is not None:
            self._drop_from_window(stack, kind, into)
            self.changed()
            return
        if kind == "tab" and into is not None:
            for p in stack.panels:
                self.tab(p, into.panels[0])
        elif kind == "side":
            self.floats.remove(stack)
            stack.set_floating(False)
            stack.weight = 1.0
            for p in stack.panels:
                p.home = self.target_side
            column = self.sides[self.target_side]
            column.insert(min(self.target_index, len(column)), stack)
            stack.z_index = 0
        elif not self._over_window(stack.pulled_x, stack.pulled_y):
            x, y, w, h = stack.box
            wx, wy = self.to_window(x, y)
            self._put_out(stack, wx, wy, w, h)
        self._rebuild()
        self.changed()

    def _drop_from_window(self, stack: DockStack, kind: str, into: DockStack | None) -> None:
        """The pointer let go of a stack with a window of its own, or of a panel out of it."""
        carried = stack.carried
        stack.carried = None
        moved = stack.panels if carried is None else [carried]
        front = stack.panels[stack.selected] if carried is None else carried
        x = stack.pulled_x - stack.grab_x
        y = stack.pulled_y - stack.grab_y
        w, h = stack.width, stack.height
        wx, wy = self.to_window(x, y)
        if kind == "tab" and into is not None:
            for p in moved:
                self.tab(p, into.panels[0])
        elif kind == "side":
            self._dock(moved[0], self.target_side, self.target_index)
            for p in moved[1:]:
                self.tab(p, moved[0])
        elif self._in_own_window(stack, stack.pulled_x, stack.pulled_y)[0]:
            if carried is None:
                self._move_window(stack, wx, wy)
            return
        elif self._over_window(stack.pulled_x, stack.pulled_y):
            self.float_panel(moved[0], x, y, w, h)
            for p in moved[1:]:
                self.tab(p, moved[0])
        elif carried is None:
            self._move_window(stack, wx, wy)
            return
        else:
            self.detach(carried, wx, wy, w, h)
        self.show(front)

    def _move_window(self, stack: DockStack, x: float, y: float) -> None:
        own = stack.own
        if own is not None:
            w, h = own.size
            lib.fin_window_place(own.number, x, y, w, h)

    def drag_line(self, line: DockLine, by: float) -> None:
        side = line.side
        column = self.sides[side]
        if line.index < 0:
            room = self.width if side < 2 else self.height
            # The right and the bottom side grow the other way.
            size = min(self.sizes[side], room * 0.6) + (by if side == 0 or side == 2 else -by)
            self.sizes[side] = max(LEAST, min(size, room * 0.6))
        else:
            a = column[line.index]
            b = column[line.index + 1]
            if a.collapsed or b.collapsed:
                return
            la = a.height if side < 2 else a.width
            lb = b.height if side < 2 else b.width
            least = min(LEAST + a.top, (la + lb) * 0.5)
            got = max(least, min(la + by, la + lb - least))
            both = a.weight + b.weight
            a.weight = max(both * got / max(la + lb, 1.0), LIGHTEST)
            b.weight = max(both - a.weight, LIGHTEST)
        self.mark_layout()

    # ---- layout ----

    def arrange(self, x: float, y: float, width: float, height: float) -> None:
        line = 5.0
        if self.lines:
            line = self.lines[0].style_number("thickness", 5.0)
        x0 = x
        y0 = y
        x1 = x + width
        y1 = y + height
        if self.sides[0]:
            size = min(self.sizes[0], width * 0.6)
            self._arrange_side(0, x, y, size, height, line)
            self._line_at(0, -1, x + size, y, line, height)
            x0 = x + size + line
        if self.sides[1]:
            size = min(self.sizes[1], width * 0.6, max(x1 - x0 - line, 0.0))
            self._arrange_side(1, x1 - size, y, size, height, line)
            x1 -= size + line
            self._line_at(1, -1, x1, y, line, height)
        across = max(x1 - x0, 0.0)
        if self.sides[2]:
            size = min(self.sizes[2], height * 0.6)
            self._arrange_side(2, x0, y, across, size, line)
            self._line_at(2, -1, x0, y + size, across, line)
            y0 = y + size + line
        if self.sides[3]:
            size = min(self.sizes[3], height * 0.6, max(y1 - y0 - line, 0.0))
            self._arrange_side(3, x0, y1 - size, across, size, line)
            y1 -= size + line
            self._line_at(3, -1, x0, y1, across, line)
        self.middle = (x0, y0, across, max(y1 - y0, 0.0))
        center = self.center
        if center is not None:
            center.place_at(x0, y0, across, max(y1 - y0, 0.0))
        for s in self.floats:
            fx, fy, fw, fh = s.box
            if s.collapsed:
                fh = s.top
            # Its tabs stay in reach.
            fx = min(max(fx, x + 60.0 - fw), x + width - 60.0)
            fy = max(min(fy, y + height - s.top), y)
            s.place_at(fx, fy, fw, fh)
        tx, ty, tw, th = self.target_box
        self.mark.place_at(tx, ty, tw, th)

    def _line_at(self, side: int, index: int, x: float, y: float, w: float, h: float) -> None:
        for line in self.lines:
            if line.side == side and line.index == index:
                line.place_at(x, y, w, h)

    def _arrange_side(self, side: int, x: float, y: float, w: float, h: float, line: float) -> None:
        column = self.sides[side]
        upright = side < 2
        room = (h if upright else w) - line * float(len(column) - 1)
        weight = 0.0
        for s in column:
            if s.collapsed:
                room -= s.top
            else:
                weight += s.weight
        room = max(room, 0.0)
        at = y if upright else x
        for i in range(len(column)):
            s = column[i]
            size = s.top if s.collapsed else room * s.weight / weight
            if upright:
                s.place_at(x, at, w, size)
            else:
                s.place_at(at, y, size, h)
            at += size
            if i + 1 < len(column):
                if upright:
                    self._line_at(side, i, x, at, w, line)
                else:
                    self._line_at(side, i, at, y, line, h)
                at += line


_outside: list[DockStack] = []  # those with windows of their own, of every space


def _closed(window: int) -> None:
    """A stack's window is gone without the user (`Window.close`): its panels go back."""
    for s in list(_outside):
        own = s.own
        if own is not None and own.number == window:
            if s.space.alive:
                s.space.take_back(s)
            else:
                _outside.remove(s)


closed_hooks.append(_closed)


def _ended() -> None:
    _outside.clear()


end_hooks.append(_ended)


class DockSpot:
    """A stack of a saved layout."""

    def __init__(self, side: int, collapsed: bool, selected: int, weight: float, box: Box) -> None:
        self.side = side  # -1: it floats
        self.collapsed = collapsed
        self.selected = selected
        self.weight = weight
        self.box = box
        self.window = False  # it has a window of its own; the box is from the space's window
        self.keys: list[str] = []


class DockLayout:
    """A saved layout, read."""

    def __init__(self) -> None:
        self.sizes: list[float] = [0.0, 0.0, 0.0, 0.0]
        self.spots: list[DockSpot] = []
        self.closed: list[tuple[str, int]] = []


def finite(text: str) -> float:
    v = float(text)
    if not -1e9 < v < 1e9:
        raise ValueError("no number of a layout")
    return v


def read_layout(text: str) -> DockLayout | None:
    """None: that is no layout."""
    lines = [line.removesuffix("\r") for line in text.split("\n")]
    if not lines or lines[0] != "docks 1":
        return None
    out = DockLayout()
    nowhere: Box = (0.0, 0.0, 0.0, 0.0)
    try:
        for line in lines[1:]:
            word, _, rest = line.partition(" ")
            if word == "panel":
                if not out.spots:
                    return None
                out.spots[-1].keys.append(rest)
            elif word == "closed":
                side, _, key = rest.partition(" ")
                out.closed.append((key, side_index(side)))
            elif word == "size":
                w = rest.split(" ")
                out.sizes[side_index(w[0])] = finite(w[1])
            elif word == "stack":
                w = rest.split(" ")
                weight = finite(w[3])
                if not 0.0 <= weight < 1e6:
                    return None
                spot = DockSpot(
                    side_index(w[0]), w[1] == "1", max(int(w[2]), 0), max(weight, LIGHTEST), nowhere
                )
                out.spots.append(spot)
            elif word == "float" or word == "window":
                w = rest.split(" ")
                box = (finite(w[2]), finite(w[3]), finite(w[4]), finite(w[5]))
                if not (box[2] > 0.0 and box[3] > 0.0):
                    return None
                spot = DockSpot(-1, w[0] == "1", max(int(w[1]), 0), 1.0, box)
                spot.window = word == "window"
                out.spots.append(spot)
            elif word:
                return None
    except (ValueError, IndexError):
        return None
    return out
