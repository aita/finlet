"""Containers that the user works: Split, with lines that move, and Tabs; Collapsing, which opens
and closes; InnerWindow; and ZoomView. Finlet's own in C++."""

from collections.abc import Callable

from _finlet import ffi, lib

from finlet.control import (
    Control,
    VBox,
    adopt,
    controls,
    get_flag,
    get_number,
    get_text,
    no_calls,
    put_number,
    put_text,
)


class Split(Control):
    """Panes side by side ("row") or one above the other ("column"), by their weights: a pane of
    weight 0 keeps its own size, and the others share the rest."""

    def __init__(self, direction: str = "row", *panes: Control) -> None:
        super().__init__(kind="Split")
        self.on_change: Callable[[], None] | None = None
        """The user moved a line."""
        put_text(self.id, "direction", direction)
        for c in panes:
            self.add_pane(c)
        if type(self) is Split:
            no_calls(self.id)

    def add_pane(self, pane: Control, weight: float = 1.0, size: float = -1.0) -> None:
        """`size`: of a pane of weight 0; below 0: as it needs."""
        before = pane.parent
        if lib.fin_split_add(self.id, pane.id, weight, size) == 0:
            raise ValueError("this control cannot be put there")
        if before is not None:
            before.children.remove(pane)
        self.children.append(pane)
        controls[pane.id] = pane

    @property
    def direction(self) -> str:
        return get_text(self.id, "direction")

    @property
    def panes(self) -> list[Control]:
        return list(self.children)

    @property
    def weights(self) -> list[float]:
        return self._each(lib.FIN_PANE_WEIGHT)

    @property
    def sizes(self) -> list[float]:
        """Of those of weight 0; below 0: as it needs."""
        return self._each(lib.FIN_PANE_SIZE)

    @property
    def shown_sizes(self) -> list[float]:
        """What each pane got at the last layout."""
        return self._each(lib.FIN_PANE_SHOWN)

    def _each(self, what: int) -> list[float]:
        out: list[float] = []
        for i in range(len(self.children)):
            v: float = lib.fin_split_get(self.id, i, what)
            out.append(v)
        return out

    def set_pane(self, i: int, weight: float, size: float = -1.0) -> None:
        """Another weight and size for a pane."""
        if lib.fin_split_set(self.id, i, weight, size) == 0:
            raise IndexError("no such pane")

    def drag(self, i: int, by: float) -> None:
        """Moves the line after pane i, as the user does it."""
        controls[self.id] = self
        lib.fin_split_drag(self.id, i, by)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what == lib.FIN_TOLD_CHANGE and on_change is not None:
            on_change()


def draw_divider(c: Control, upright: bool) -> None:
    """In a `draw`: a thin line along the middle, thicker under the pointer."""
    lib.fin_draw_divider(c.id, 1 if upright else 0)


class TabPage(Control):
    """What a tab shows. `on_close`, when it is given, gives the tab a cross."""

    def __init__(
        self, title: str, content: Control | None = None, on_close: Callable[[], None] | None = None
    ) -> None:
        super().__init__(kind="TabPage")
        self._on_close: Callable[[], None] | None = None
        self.title = title
        if on_close is not None:
            self.on_close = on_close
        if content is not None:
            content.set_anchor("full")
            adopt(self.id, self.children, content)
        if type(self) is TabPage:
            no_calls(self.id)

    @property
    def title(self) -> str:
        return get_text(self.id, "title")

    @title.setter
    def title(self, value: str) -> None:
        put_text(self.id, "title", value)

    @property
    def on_close(self) -> Callable[[], None] | None:
        return self._on_close

    @on_close.setter
    def on_close(self, value: Callable[[], None] | None) -> None:
        self._on_close = value
        lib.fin_closable(self.id, 1 if value is not None else 0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_close = self._on_close
        if what == lib.FIN_TOLD_CLOSED and on_close is not None:
            on_close()


def tab_spots(of: Control, pages: list[TabPage], room: float) -> list[tuple[float, float]]:
    """The x and the width of each page's tab in a strip that wide, along the top of a control."""
    out: list[tuple[float, float]] = []
    ids = ffi.new("long long[]", [p.id for p in pages])
    for i in range(len(pages)):
        at = lib.fin_tab_spot(of.id, ids, len(pages), room, i)
        x: float = at.x
        width: float = at.y
        out.append((x, width))
    return out


def tab_at(spots: list[tuple[float, float]], x: float) -> int:
    """The tab there; -1: none."""
    for i in range(len(spots)):
        if spots[i][0] <= x < spots[i][0] + spots[i][1]:
            return i
    return -1


def draw_tabs(of: Control, pages: list[TabPage], selected: int, top: float, room: float) -> None:
    """In a `draw`: the strip along the top of a control, with a tab for each page."""
    ids = ffi.new("long long[]", [p.id for p in pages])
    lib.fin_draw_tabs(of.id, ids, len(pages), selected, top, room)


class Tabs(Control):
    """Pages, one shown at a time, by the tabs on top."""

    def __init__(self, on_change: Callable[[int], None] | None = None) -> None:
        super().__init__(kind="Tabs")
        self.on_change = on_change
        if type(self) is Tabs:
            no_calls(self.id)

    @property
    def pages(self) -> list[TabPage]:
        return [c for c in self.children if isinstance(c, TabPage)]

    def add_page(self, page: TabPage, index: int = -1) -> TabPage:
        """Before the page at `index`, or last."""
        before = page.parent
        if lib.fin_tabs_add(self.id, page.id, index) == 0:
            raise ValueError("this page cannot be put there")
        if before is not None:
            before.children.remove(page)
        if index < 0 or index >= len(self.children):
            self.children.append(page)
        else:
            self.children.insert(index, page)
        controls[page.id] = page
        return page

    def remove_page(self, page: TabPage) -> None:
        """Takes a page out, and destroys it."""
        if page.parent is not self:
            raise ValueError("this page is not here")
        if lib.fin_tabs_remove(self.id, page.id) != 0:
            self.children.remove(page)

    @property
    def selected(self) -> int:
        return int(get_number(self.id, "selected"))

    @selected.setter
    def selected(self, i: int) -> None:
        put_number(self.id, "selected", float(i))

    @property
    def page(self) -> TabPage | None:
        """The one that is shown."""
        pages = self.pages
        i = self.selected
        return pages[i] if 0 <= i < len(pages) else None

    def choose(self, i: int) -> None:
        """As the user does it."""
        self.act("choose", float(i))

    def tab_places(self) -> list[tuple[float, float]]:
        """Each tab's x and width."""
        out: list[tuple[float, float]] = []
        for i in range(len(self.children)):
            at = lib.fin_tabs_spot(self.id, i)
            x: float = at.x
            width: float = at.y
            out.append((x, width))
        return out

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what == lib.FIN_TOLD_CHANGE and on_change is not None:
            on_change(int(a))


# ---- what opens, moves and zooms ----


class Collapsing(VBox):
    """A heading that shows and hides what is in `body`."""

    def __init__(
        self,
        text: str,
        *content: Control,
        is_open: bool = False,
        on_change: Callable[[bool], None] | None = None,
    ) -> None:
        super().__init__(kind="Collapsing")
        self.on_change = on_change
        self.header = Control(given=lib.fin_widget_part(self.id, lib.FIN_PART_HEADER))
        """The line that opens and closes it."""
        self.body = VBox(given=lib.fin_widget_part(self.id, lib.FIN_PART_BODY))
        self.text = text
        self.is_open = is_open
        self.take_part(self.header)
        self.take_part(self.body)
        self.body.add(*content)
        if type(self) is Collapsing:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, value: str) -> None:
        put_text(self.id, "text", value)

    @property
    def is_open(self) -> bool:
        return get_flag(self.id, "open")

    @is_open.setter
    def is_open(self, on: bool) -> None:
        put_number(self.id, "open", 1.0 if on else 0.0)

    def toggle(self) -> None:
        """As the user does it."""
        self.act("toggle", 0.0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_change = self.on_change
        if what == lib.FIN_TOLD_CHANGE and on_change is not None:
            on_change(a != 0.0)


class InnerWindow(Control):
    """A window inside a window, in a frame like the system's: the user moves it by its title,
    resizes it at its sides, folds it to the title and closes it. Put it into a `Panel` or a root,
    at `x` and `y`; a size of 0 is what `body` needs. It stays inside that control, also when that
    gets smaller.

    With `on_close` it has a button for that, which calls it; the program closes it with `destroy`,
    or hides it. (A window of the system is `App.open_window`.)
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
        super().__init__(kind="InnerWindow")
        self._on_close: Callable[[], None] | None = None
        self.body = VBox(given=lib.fin_widget_part(self.id, lib.FIN_PART_BODY))
        self.options(x=x, y=y)
        self.resize(width, height)
        self.title = title
        self.resizable = resizable
        self.collapsible = collapsible
        if on_close is not None:
            self.on_close = on_close
        self.take_part(self.body)
        if content is not None:
            self.body.add_child(content.options(grow=1.0))
        if type(self) is InnerWindow:
            no_calls(self.id)

    @property
    def title(self) -> str:
        return get_text(self.id, "title")

    @title.setter
    def title(self, value: str) -> None:
        put_text(self.id, "title", value)

    @property
    def resizable(self) -> bool:
        return get_flag(self.id, "resizable")

    @resizable.setter
    def resizable(self, on: bool) -> None:
        put_number(self.id, "resizable", 1.0 if on else 0.0)

    @property
    def collapsible(self) -> bool:
        return get_flag(self.id, "collapsible")

    @collapsible.setter
    def collapsible(self, on: bool) -> None:
        put_number(self.id, "collapsible", 1.0 if on else 0.0)

    @property
    def on_close(self) -> Callable[[], None] | None:
        return self._on_close

    @on_close.setter
    def on_close(self, value: Callable[[], None] | None) -> None:
        self._on_close = value
        lib.fin_closable(self.id, 1 if value is not None else 0)

    @property
    def folded(self) -> bool:
        return get_flag(self.id, "folded")

    def fold(self, on: bool) -> None:
        """Leaves only the title, or shows all again."""
        put_number(self.id, "folded", 1.0 if on else 0.0)

    @property
    def open_size(self) -> tuple[float, float]:
        """What was asked for, or the user made; of a folded one, when it is open again."""
        return get_number(self.id, "width"), get_number(self.id, "height")

    @property
    def bar_height(self) -> float:
        return self.style_number("tab_height", 28.0)

    def bring_to_front(self) -> None:
        """Over the others in the same control."""
        self.act("front", 0.0)

    def pull(self, dx: int, dy: int, by_x: float, by_y: float) -> None:
        """Moves a side (`dx`, `dy`: -1, 0 or 1), and leaves the one across from it."""
        lib.fin_inner_pull(self.id, dx, dy, by_x, by_y)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_close = self._on_close
        if what == lib.FIN_TOLD_CLOSED and on_close is not None:
            on_close()


class ZoomView(Control):
    """Shows a control bigger or smaller: the wheel zooms, and a drag beside its widgets, or with
    the middle button, moves it."""

    def __init__(
        self, content: Control, *, zoom: float = 1.0, least: float = 0.1, most: float = 8.0
    ) -> None:
        super().__init__(kind="ZoomView")
        self.content = content
        self.least = least
        self.most = most
        self.zoom = zoom
        lib.fin_zoom_show(self.id, content.id)
        self.take_part(content)
        if type(self) is ZoomView:
            no_calls(self.id)

    @property
    def zoom(self) -> float:
        return get_number(self.id, "zoom")

    @zoom.setter
    def zoom(self, value: float) -> None:
        put_number(self.id, "zoom", value)

    @property
    def least(self) -> float:
        """How far the user may zoom."""
        return get_number(self.id, "least")

    @least.setter
    def least(self, value: float) -> None:
        put_number(self.id, "least", value)

    @property
    def most(self) -> float:
        return get_number(self.id, "most")

    @most.setter
    def most(self, value: float) -> None:
        put_number(self.id, "most", value)

    @property
    def view_x(self) -> float:
        """Where the content's corner is."""
        return get_number(self.id, "view_x")

    @property
    def view_y(self) -> float:
        return get_number(self.id, "view_y")

    def move_view(self, x: float, y: float) -> None:
        """Puts the content's corner there."""
        put_number(self.id, "view_x", x)
        put_number(self.id, "view_y", y)

    def zoom_at(self, zoom: float, x: float, y: float) -> None:
        """Another zoom; what is at a place of the view stays there."""
        lib.fin_zoom_at(self.id, zoom, x, y)
