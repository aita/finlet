"""Menus, dialogs, tooltips, panes and lists, without a window."""

from collections.abc import Callable

import finlet as ui
from finlet.control import CTRL, PRIMARY, SHIFT, Control

CMD = CTRL | PRIMARY


def middle(c: Control) -> tuple[float, float]:
    x, y, w, h = c.window_rect
    return x + w * 0.5, y + h * 0.5


def test_menu() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    bar = ui.MenuBar()
    more = [ui.MenuItem("Deep", lambda: heard.append("deep"))]
    file = bar.add_menu(
        "File",
        [
            ui.MenuItem("Open", lambda: heard.append("open"), shortcut="ctrl+o"),
            ui.separator(),
            ui.MenuItem("Off", lambda: heard.append("off"), enabled=False),
            ui.MenuItem("More", items=more),
        ],
    )
    edit = bar.add_menu("Edit", [ui.MenuItem("Undo", lambda: heard.append("undo"))])
    app.root.add(bar.options(anchor="top_wide"))
    app.key("o", CMD)
    assert heard == ["open"]
    app.click_on(file)
    layer = bar.layer
    assert layer is not None and bar.opened is file
    app.frame()
    panel = layer.popup(0)
    assert panel.y >= file.window_rect[1] + file.height - 0.5 and panel.height > 40.0
    # Over the other title: its menu, with the pointer alone.
    x, y = middle(edit)
    app.pointer("move", x, y)
    app.frame()
    assert bar.opened is edit
    app.key("left")
    assert bar.opened is file
    app.key("down")
    app.key("down")  # past the line and what is off
    app.key("right")
    app.key("enter")
    assert heard == ["open", "deep"] and bar.opened is None
    app.click_on(edit)
    app.click(200.0, 250.0)
    assert bar.opened is None and len(heard) == 2
    app.end()


def test_popup_windows() -> None:
    app = ui.TestApp(200.0, 100.0)
    app.screen(-100.0, -50.0, 600.0, 400.0)
    heard: list[str] = []
    more = [ui.MenuItem(f"More {i}", lambda: heard.append("more")) for i in range(5)]
    items = [ui.MenuItem("One", lambda: heard.append("one"))]
    layer = ui.popup_menu(items, app.root, 10.0, 10.0)
    app.frame()
    assert layer.depth() == 1 and layer.popup_window(0) == 0  # it fits
    assert layer.popup(0).window == 0
    layer.close()
    items.append(ui.MenuItem("More", items=more))
    items.extend([ui.MenuItem(f"Item {i}") for i in range(4)])
    layer = ui.popup_menu(items, app.root, 150.0, 60.0)
    app.frame()
    n = layer.popup_window(0)
    panel = layer.popup(0)
    assert n > 0 and panel.window == n and layer.popup_place(0) == (150.0, 60.0)
    assert app.triangles(n) > 0 and panel.x == 0.0 and panel.height > 100.0
    # The keys come to the menu's own window, and go on to the popup.
    app.key("down")
    app.key("down")
    app.key("right")
    app.frame()
    assert layer.depth() == 2 and layer.popup_window(1) > 0
    assert abs(layer.popup_place(1)[0] - 150.0 - panel.width) < 12.0
    app.key("enter")
    app.frame()
    assert heard == ["more"] and not layer.alive and not panel.alive
    # A press in the popup, and one beside it.
    layer = ui.popup_menu(items, app.root, 150.0, 60.0)
    app.frame()
    app.click(10.0, 12.0, window=layer.popup_window(0))
    assert heard == ["more", "one"] and not layer.alive
    layer = ui.popup_menu(items, app.root, 150.0, 60.0)
    app.click(5.0, 5.0)
    assert not layer.alive
    # Near the end of the screen it opens upwards and to the left.
    app.screen(0.0, -300.0, 200.0, 400.0)
    layer = ui.popup_menu(items, app.root, 190.0, 90.0)
    x, y = layer.popup_place(0)
    assert x < 190.0 and y < 0.0
    layer.close()
    app.end()


def test_submenu_by_both() -> None:
    """A submenu that the pointer opened, and the right key then."""
    app = ui.TestApp()
    heard: list[str] = []
    bar = ui.MenuBar()
    title = bar.add_menu(
        "File",
        [
            ui.MenuItem("More", items=[ui.MenuItem(n, _hears(heard, n)) for n in ("one", "two")]),
            ui.MenuItem("Even more", items=[ui.MenuItem("three", _hears(heard, "three"))]),
        ],
    )
    app.root.add(bar.options(anchor="top_wide"))
    app.click_on(title)
    app.frame()
    layer = bar.layer
    assert layer is not None
    x, y = middle(layer.line(0, 0))
    app.frame(1.0)
    app.pointer("move", x, y)
    app.frame()
    assert layer.depth() == 2
    app.key("right")
    assert layer.depth() == 2 and layer.active == 1
    app.key("down")
    # Back over the first menu, another submenu: the keys are the first one's again.
    app.frame(1.0)
    x, y = middle(layer.line(0, 1))
    app.pointer("move", x, y)
    app.frame()
    assert layer.depth() == 2 and layer.active == 0
    app.key("right")
    app.key("enter")
    assert heard == ["three"] and bar.opened is None
    app.end()


def _hears(heard: list[str], name: str) -> Callable[[], None]:
    def run() -> None:
        heard.append(name)

    return run


def test_dropdown() -> None:
    app = ui.TestApp()
    heard: list[int] = []
    d = ui.Dropdown(["one", "two", "three"], 0, lambda i: heard.append(i))
    app.root.add(d.options(x=20.0, y=20.0, width=120.0))
    app.click_on(d)
    app.key("down")
    app.key("enter")
    assert heard == [1] and d.value == "two" and d.focused
    many = ui.Dropdown([f"item {i}" for i in range(100)], 90)
    app.root.add(many.options(x=20.0, y=60.0))
    app.click_on(many)
    app.key("up")
    app.key("enter")
    assert many.selected == 89
    app.end()


def test_a_long_message_wraps() -> None:
    app = ui.TestApp()
    d = ui.message("A long text. " * 30)
    app.frame()
    app.frame()
    said = d.body.children[0]
    assert said.width == 320.0 and said.height > 60.0
    d.close()
    app.end()


def test_dialog() -> None:
    app = ui.TestApp()
    heard: list[int] = []
    behind = ui.Button("behind", lambda: heard.append(100))
    app.root.add(behind.options(x=0.0, y=0.0))
    app.frame()
    behind.grab_focus()
    d = ui.message("Really?", "Quit", ["No", "Yes"], lambda i: heard.append(i))
    app.frame()
    app.click_on(behind)
    assert len(heard) == 0
    app.key("enter")
    assert heard == [1] and not d.alive and behind.focused
    ui.message("Again?", on_answer=lambda i: heard.append(i))
    app.frame()
    app.frame()
    app.key("escape")
    assert heard == [1, -1]
    t = ui.toast("Saved", 1.0)
    app.frame()
    assert t.alive
    app.frame(1.1)
    assert not t.alive
    app.end()


def test_tooltip() -> None:
    app = ui.TestApp()
    b = ui.Button("b").options(x=10.0, y=10.0, tooltip="It does something")
    app.root.add(b)
    app.frame()
    app.pointer("move", 15.0, 15.0)
    app.frame()
    n = app.triangles()
    app.frame(0.6)
    app.frame()
    assert app.triangles() > n
    app.pointer("move", 300.0, 200.0)
    app.frame()
    assert app.triangles() <= n
    app.end()


def test_panes() -> None:
    app = ui.TestApp(407.0, 300.0)
    a = ui.Panel()
    b = ui.Panel()
    s = ui.Split("row", a, b).options(anchor="full")
    app.root.add(s)
    app.frame()
    assert a.width == 200.0 and b.width == 200.0 and b.x == 207.0
    app.pointer("move", 202.0, 100.0)
    app.pointer("down", 202.0, 100.0)
    app.pointer("move", 102.0, 100.0)
    app.pointer("up", 102.0, 100.0)
    app.frame()
    assert abs(a.width - 100.0) < 0.01 and abs(b.width - 300.0) < 0.01
    moved: list[int] = []
    s.on_change = lambda: moved.append(1)
    c = ui.Panel()
    s.add_pane(c, 0.0, 53.0)
    s.set_pane(0, 1.0)
    s.set_pane(1, 1.0)
    app.frame()
    assert s.panes == [a, b, c] and s.shown_sizes == [170.0, 170.0, 53.0] and s.sizes[2] == 53.0
    s.drag(1, 9.0)
    app.frame()
    assert moved == [1] and c.width == 44.0 and s.weights[2] == 0.0
    b.destroy()
    app.frame()
    assert s.panes == [a, c] and c.x == a.width + 7.0
    s.destroy()
    heard: list[int] = []
    tabs = ui.Tabs(lambda i: heard.append(i)).options(anchor="full")
    first = ui.TabPage("First", ui.Label("1"))
    second = ui.TabPage("Second", ui.Label("2"), lambda: heard.append(-1))
    tabs.add_page(first)
    tabs.add_page(second)
    app.root.add(tabs)
    app.frame()
    assert first.visible and not second.visible
    x, w = tabs.tab_places()[1]
    app.click(x + 5.0, 10.0)
    assert heard == [1] and second.visible and tabs.page is second
    app.click(x + w - 10.0, 10.0)
    assert heard == [1, -1]
    second.on_close = None
    app.click(x + w - 20.0, 10.0)
    assert heard == [1, -1]
    before = tabs.add_page(ui.TabPage("Before"), 0)
    assert tabs.pages == [before, first, second] and tabs.page is second and tabs.selected == 2
    second.title = "A longer title"
    app.frame()
    assert tabs.tab_places()[2][1] > w
    tabs.remove_page(before)
    tabs.remove_page(second)
    assert tabs.page is first and first.visible and tabs.pages == [first]
    app.end()


def test_lists() -> None:
    app = ui.TestApp(200.0, 100.0)
    heard: list[str] = []
    names = [f"row {i}" for i in range(1000)]
    v = ui.ListView(
        names,
        on_select=lambda i: heard.append(f"s{i}"),
        on_activate=lambda i: heard.append(f"a{i}"),
    )
    app.root.add(v.options(anchor="full"))
    app.frame()
    assert app.triangles() < 2000  # only what shows is drawn
    app.click(20.0, 30.0)
    assert v.selected == 1 and heard == ["s1"] and v.focused
    app.key("down")
    app.key("enter")
    assert heard == ["s1", "s2", "a2"]
    app.key("end")
    app.frame()
    assert v.selected == 999 and v.scroll[1] > 23000.0
    v.multiple = True
    app.key("up", SHIFT)
    assert v.selection == {998, 999}
    moved: list[int] = []
    v.on_move = lambda a, b: moved.extend([a, b])
    v.scroll_to(0.0, 0.0)
    app.frame()
    app.pointer("down", 20.0, 5.0)
    app.pointer("move", 20.0, 64.0)
    app.pointer("up", 20.0, 64.0)
    assert moved == [0, 2]
    app.end()


class Bars(ui.ListView):
    """Rows of its own, each higher than the one before."""

    def __init__(self) -> None:
        super().__init__(wrap=True, follow=True)
        self.there = 4
        self.drawn: list[int] = []

    def count(self) -> int:
        return self.there

    def height_of(self, i: int, width: float) -> float:
        return 10.0 * float(i + 1)

    def draw_row(
        self, p: ui.Painter, i: int, x: float, y: float, width: float, height: float, states: int
    ) -> None:
        self.drawn.append(i)
        p.rect(x, y, width, height, self.rows.text_look("", states).color)


def test_rows_of_different_heights() -> None:
    app = ui.TestApp(200.0, 100.0)
    v = Bars()
    app.root.add(v.options(anchor="full"))
    app.frame()
    app.frame()
    assert v.row_top(3) == 60.0 and v.row_at(59.0) == 2 and v.row_at(60.0) == 3
    assert v.drawn[:4] == [0, 1, 2, 3]
    v.selected = 3
    v.scroll_to(0.0, 1000.0)
    v.there = 9
    v.refresh(4)
    app.frame()
    assert v.scroll == v.max_scroll and v.scroll[1] > 300.0 and v.selected == 3
    v.destroy()
    text = "one two three four five six seven eight nine ten eleven twelve thirteen"
    log = ui.ListView([text, "b"], wrap=True)
    app.root.add(log.options(anchor="full"))
    app.frame()
    assert log.row_top(1) > 30.0
    log.scroll_to_end()
    log.items = [text, text, text]
    app.frame()
    assert log.scroll == log.max_scroll and log.scroll[1] > 0.0
    log.items = ["a", "b", "c"]
    app.frame()
    assert log.row_top(1) == 24.0 and log.count() == 3
    log.multiple = True
    log.selection = {0, 2}
    log.row_height = 30.0
    assert log.selection == {0, 2}
    app.end()


def test_tree() -> None:
    app = ui.TestApp(200.0, 200.0)
    leaf = ui.TreeNode("leaf")
    top = ui.TreeNode("top", [ui.TreeNode("a"), leaf])
    v = ui.TreeView([top, ui.TreeNode("other")])
    app.root.add(v.options(anchor="full"))
    app.frame()
    assert v.count() == 2
    app.click(10.0, 10.0)
    assert top.open and v.count() == 4
    app.click(50.0, 58.0)
    assert v.selected_node is leaf
    app.key("left")
    assert v.selected_node is top
    app.key("left")
    assert not top.open and v.count() == 2
    app.end()


def test_windows() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    w = app.open_window("Second", 200.0, 100.0)
    b = ui.Button("there", lambda: heard.append("there"))
    w.root.add(b)
    app.click_on(b)
    assert b.window == w.number and heard == ["there"] and w.size == (200.0, 100.0)
    w.on_closed = lambda: heard.append("closed")
    w.close()
    app.frame()
    assert not w.is_open and not b.alive and heard == ["there", "closed"]
    app.end()


def test_closing_a_window_closes_what_is_open() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    w = app.open_window("Second", 200.0, 100.0)
    d = ui.message(
        "Sure?", buttons=["No", "Yes"], on_answer=lambda i: heard.append(f"{i}"), window=w
    )
    b = ui.Button("b")
    w.root.add(b)
    menu = ui.popup_menu([ui.MenuItem("x")], b, 0.0, 0.0, lambda: heard.append("menu"))
    other = ui.popup_menu([ui.MenuItem("x")], app.root, 0.0, 0.0, lambda: heard.append("other"))
    app.frame()
    w.on_closed = lambda: heard.append("closed")
    w.close()
    app.frame()
    assert heard == ["menu", "-1", "closed"] and not d.alive and not menu.alive and other.alive
    app.end()


def test_end_in_a_callback() -> None:
    """Whatever calls it, the rest of the call goes on, and another program can be made."""
    for how in range(5):
        app = ui.TestApp()
        heard: list[str] = []

        def leave(app: ui.TestApp = app, heard: list[str] = heard) -> None:
            app.end()
            heard.append("end")

        b = ui.Button("Quit", leave)
        app.root.add(b)
        if how == 0:
            app.click_on(b)
        elif how == 1:
            ui.after(0.01, leave)
            app.frame(0.1)
        elif how == 2:
            w = app.open_window("Second", 200.0, 100.0)
            w.on_closed = leave
            w.close()
        elif how == 3:
            app.root.add(Leaves(leave))
            app.frame()
        else:
            ui.Shortcut("ctrl+q", leave)
            app.key("q", CMD)
        assert heard == ["end"] and not b.alive
        app.end()


class Leaves(ui.Control):
    def __init__(self, leave: Callable[[], None]) -> None:
        super().__init__()
        self.leave = leave

    def draw(self, p: ui.Painter) -> None:
        self.leave()


def main() -> None:
    test_submenu_by_both()
    test_closing_a_window_closes_what_is_open()
    test_end_in_a_callback()
    test_menu()
    test_popup_windows()
    test_dropdown()
    test_dialog()
    test_a_long_message_wraps()
    test_tooltip()
    test_panes()
    test_lists()
    test_tree()
    test_windows()
    print("popups: ok")


if __name__ == "__main__":
    main()
