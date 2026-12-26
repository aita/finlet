"""What shows over the rest: menus, dropdowns, dialogs, tooltips and toasts. Finlet's own in C++.

Each lives inside its window, in a root control over the others. A menu's and a dialog's root is
modal: nothing behind it gets input until it closes. A menu or a tooltip that would not fit into the
window gets one of its own, where the system has such windows; the root stays, and gives it the keys.
"""

from collections.abc import Callable

from _finlet import ffi, lib

from finlet.app import Window, end_hooks, hooks
from finlet.control import (
    Control,
    HBox,
    Shortcut,
    VBox,
    controls,
    gone,
    get_number,
    get_text,
    no_calls,
    put_number,
    put_text,
)
from finlet.widgets import Button, Label


class Layer(Control):
    """A modal root over a window, that places popups; a press beside them closes it."""

    def __init__(self, on_closed: Callable[[], None] | None = None, *, given: int = 0) -> None:
        super().__init__(kind="Layer", given=given)
        self.on_closed = on_closed
        self.told_late = True
        if given == 0:
            no_calls(self.id)

    def open(self, window: int, inside_only: bool = False) -> None:
        """Shows it. Then `put` the popups. With `inside_only` none gets a window of its own (which
        would not get what is typed)."""
        controls[self.id] = self
        put_number(self.id, "inside_only", 1.0 if inside_only else 0.0)
        lib.fin_popup_open(self.id, window)

    def put(self, popup: Control, x: float, y: float, width: float, height: float) -> None:
        """A popup below a rectangle of the window, or above it where there is more room."""
        controls[popup.id] = popup
        lib.fin_layer_put(self.id, popup.id, x, y, width, height, 0)

    def put_menu(
        self, items: "list[MenuItem]", x: float, y: float, width: float, height: float
    ) -> None:
        _send(self.id, items)
        lib.fin_layer_menu(self.id, x, y, width, height)

    def close(self) -> None:
        lib.fin_widget_do(self.id, b"close", 0.0)

    def depth(self) -> int:
        """How many popups are open: a menu, and the ones that opened from it."""
        n: int = lib.fin_layer_depth(self.id)
        return n

    def popup(self, i: int) -> Control:
        """One of them; with `line`, an item of a menu (the lines between are not counted)."""
        return Control(given=lib.fin_layer_popup(self.id, i))

    def line(self, i: int, line: int) -> Control:
        return Control(given=lib.fin_layer_line(self.id, i, line))

    def popup_window(self, i: int) -> int:
        """The window of its own that a popup has, or 0; and where that is, in the layer's."""
        n: int = lib.fin_layer_window(self.id, i)
        return n

    def popup_place(self, i: int) -> tuple[float, float]:
        at = lib.fin_layer_place(self.id, i)
        x: float = at.x
        y: float = at.y
        return x, y

    @property
    def active(self) -> int:
        """Which menu has the keys; -1: none."""
        i: int = lib.fin_layer_active(self.id)
        return i

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_closed = self.on_closed
        if what == lib.FIN_TOLD_CLOSED and on_closed is not None:
            on_closed()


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


_menus: dict[int, list[MenuItem]] = {}
"""What each control showed last, by the numbers that the items have in C++."""


def _send(control: int, items: list[MenuItem]) -> None:
    """The items as they are now, for `control` to show."""
    for old in list(_menus):
        if lib.fin_control_exists(old) == 0:
            del _menus[old]
    numbered: list[MenuItem] = []
    _send_items(items, 0, numbered)
    _menus[control] = numbered


def _send_items(items: list[MenuItem], depth: int, numbered: list[MenuItem]) -> None:
    for item in items:
        item.refresh()
        more = item.items
        flags: int = lib.FIN_ITEM_CHECKED if item.checked else 0
        if not item.enabled:
            flags |= lib.FIN_ITEM_OFF
        if more is not None:
            flags |= lib.FIN_ITEM_MENU
        lib.fin_menu_add(item.text.encode(), item.shortcut.encode(), depth, flags)
        numbered.append(item)
        if more is not None:
            _send_items(more, depth + 1, numbered)


@ffi.def_extern()
def finlet_menu(control: int, item: int) -> None:
    items = _menus.get(control)
    if items is not None and item < len(items):
        items[item].run()


def popup_menu(
    items: list[MenuItem],
    owner: Control,
    x: float = 0.0,
    y: float = 0.0,
    on_closed: Callable[[], None] | None = None,
) -> Layer:
    """Opens a menu at a point of a control: popup_menu(items, self, e.x, e.y)."""
    layer = Layer(on_closed)
    wx, wy = owner.to_window(x, y)
    layer.open(max(owner.window, 0))
    layer.put_menu(items, wx, wy, 0.0, 0.0)
    return layer


class MenuButton(Button):
    """A button that opens a menu."""

    def __init__(self, text: str, items: list[MenuItem]) -> None:
        super().__init__(text, kind="MenuButton")
        self.items = items
        if type(self) is MenuButton:
            no_calls(self.id)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        super().told(what, a, b, text)
        if what == lib.FIN_TOLD_PRESS:
            _send(self.id, self.items)
            lib.fin_menu_give(self.id, 0)


class MenuTitle(Control):
    """A word in a MenuBar."""

    def __init__(self, bar: "MenuBar", text: str, items: list[MenuItem]) -> None:
        super().__init__(given=lib.fin_menu_title(bar.id, text.encode()))
        self.text = text
        self.items = items
        self.on_open: Callable[[], None] | None = None
        """Before it opens: to set what is checked and enabled."""


class MenuBar(HBox):
    """The menus along the top of a window. Its items' shortcuts work while it is there."""

    def __init__(self) -> None:
        super().__init__(kind="MenuBar")
        self.titles: list[MenuTitle] = []
        self.shortcuts: list[Shortcut] = []
        no_calls(self.id)

    def add_menu(
        self, text: str, items: list[MenuItem], on_open: Callable[[], None] | None = None
    ) -> MenuTitle:
        title = MenuTitle(self, text, items)
        title.on_open = on_open
        self.titles.append(title)
        self.take_part(title)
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

    @property
    def opened(self) -> MenuTitle | None:
        """The title whose menu is open, and the layer of that menu."""
        i: int = lib.fin_menu_opened(self.id)
        return self.titles[i] if i >= 0 else None

    @property
    def layer(self) -> Layer | None:
        n: int = lib.fin_menu_layer(self.id)
        return Layer(given=n) if n != 0 else None

    def open_title(self, title: MenuTitle) -> None:
        for i in range(len(self.titles)):
            if self.titles[i] is title:
                self.act("open", float(i))

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_OPEN:
            title = self.titles[int(a)]
            on_open = title.on_open
            if on_open is not None:
                on_open()
            _send(self.id, title.items)
            lib.fin_menu_give(self.id, int(a))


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
        self,
        options: list[str],
        selected: int = 0,
        on_change: Callable[[int], None] | None = None,
        *,
        kind: str = "Dropdown",
    ) -> None:
        super().__init__(kind=kind)
        self._choices = options
        self._sent: list[str] = []
        self.on_change = on_change
        self._send()
        put_number(self.id, "selected", float(selected))
        if type(self) is Dropdown:
            no_calls(self.id)

    def _send(self) -> None:
        """What there is to choose from, if that changed."""
        if self._sent != self._choices:
            self._sent = list(self._choices)
            lib.fin_list_cut(self.id, 0)
            for text in self._sent:
                lib.fin_list_add(self.id, text.encode())

    @property
    def choices(self) -> list[str]:
        """What there is to choose from. It looks at a changed list when it opens; or give it one."""
        return self._choices

    @choices.setter
    def choices(self, value: list[str]) -> None:
        self._choices = value
        self._send()

    @property
    def selected(self) -> int:
        """Which is chosen; -1: none."""
        return int(get_number(self.id, "selected"))

    @selected.setter
    def selected(self, i: int) -> None:
        """The program's: `on_change` does not hear it."""
        put_number(self.id, "selected", float(i))

    @property
    def value(self) -> str:
        """The text of what is chosen, or typed."""
        i = self.selected
        return self._choices[i] if 0 <= i < len(self._choices) else ""

    def choose(self, i: int) -> None:
        """As the user does it."""
        self._send()
        self.act("choose", float(i))

    def open(self) -> None:
        self.act("open", 0.0)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_OPEN:
            self._send()
        elif what == lib.FIN_TOLD_CHANGE:
            on_change = self.on_change
            if on_change is not None:
                on_change(int(a))


class ComboBox(Dropdown):
    """A Dropdown whose list has a search field. With `free` the user may enter a text that is not
    in it: then `selected` is -1, `value` that text, and `on_change` gets -1."""

    def __init__(
        self,
        options: list[str],
        selected: int = -1,
        on_change: Callable[[int], None] | None = None,
        *,
        free: bool = False,
        rows: int = 10,
    ) -> None:
        super().__init__(options, selected, on_change, kind="ComboBox")
        self.free = free
        self.rows = rows
        if type(self) is ComboBox:
            no_calls(self.id)

    @property
    def free(self) -> bool:
        return get_number(self.id, "free") != 0.0

    @free.setter
    def free(self, value: bool) -> None:
        put_number(self.id, "free", 1.0 if value else 0.0)

    @property
    def rows(self) -> int:
        """How many of the list show at once, at most."""
        return int(get_number(self.id, "rows"))

    @rows.setter
    def rows(self, value: int) -> None:
        put_number(self.id, "rows", float(value))

    @property
    def typed(self) -> str:
        """The text of the user's own; the program's does not reach `on_change`."""
        return get_text(self.id, "value")

    @typed.setter
    def typed(self, text: str) -> None:
        self.selected = -1
        put_text(self.id, "value", text)

    @property
    def value(self) -> str:
        i = self.selected
        return self._choices[i] if 0 <= i < len(self._choices) else self.typed

    def type_in(self, text: str) -> None:
        """Takes a text of the user's own, as the user does it."""
        controls[self.id] = self
        lib.fin_widget_choose(self.id, text.encode())


# ---- dialogs ----


class Dialog(Control):
    """A box over the window, with the rest shaded until `close`. What it shows goes into `body`,
    its buttons into `buttons`."""

    def __init__(self, title: str = "", *, on_cancel: Callable[[], None] | None = None) -> None:
        super().__init__(kind="Dialog")
        self.on_cancel = on_cancel
        self.told_late = True
        self.body = VBox(given=lib.fin_dialog_part(self.id, lib.FIN_DIALOG_BODY))
        self.buttons = HBox(given=lib.fin_dialog_part(self.id, lib.FIN_DIALOG_BUTTONS))
        put_text(self.id, "title", title)
        self.take_part(self.body)
        self.take_part(self.buttons)
        if type(self) is Dialog:
            no_calls(self.id)

    def open(self, window: Window | None = None) -> None:
        controls[self.id] = self
        lib.fin_popup_open(self.id, window.number if window is not None else 0)

    def cancel(self) -> None:
        """Closes it as Escape does."""
        self.act("cancel", 0.0)

    def close(self) -> None:
        self.act("close", 0.0)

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

    def told(self, what: int, a: float, b: float, text: str) -> None:
        on_cancel = self.on_cancel
        if what == lib.FIN_TOLD_CLOSED and on_cancel is not None:
            on_cancel()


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


def toast(text: str, seconds: float = 2.5, window: Window | None = None) -> Control:
    """A line at the bottom of the window that goes by itself."""
    n = window.number if window is not None else 0
    return Control(given=lib.fin_toast(text.encode(), seconds, n))


def _forget() -> None:
    gone.clear()


def _ended() -> None:
    gone.clear()
    _menus.clear()


hooks.append(_forget)
end_hooks.append(_ended)
