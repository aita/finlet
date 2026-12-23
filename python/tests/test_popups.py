"""Menus, dialogs, tooltips, panes and lists, without a window."""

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
    panel = layer.panels[0]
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
    app = ui.TestApp(405.0, 300.0)
    a = ui.Panel()
    b = ui.Panel()
    s = ui.Split("row", a, b).options(anchor="full")
    app.root.add(s)
    app.frame()
    assert a.width == 200.0 and b.width == 200.0 and b.x == 205.0
    app.pointer("move", 202.0, 100.0)
    app.pointer("down", 202.0, 100.0)
    app.pointer("move", 102.0, 100.0)
    app.pointer("up", 102.0, 100.0)
    app.frame()
    assert abs(a.width - 100.0) < 0.01 and abs(b.width - 300.0) < 0.01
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
    tabs.remove_page(second)
    assert tabs.page is first and first.visible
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
    app.pointer("move", 20.0, 60.0)
    app.pointer("up", 20.0, 60.0)
    assert moved == [0, 2]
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


def main() -> None:
    test_menu()
    test_dropdown()
    test_dialog()
    test_tooltip()
    test_panes()
    test_lists()
    test_tree()
    test_windows()
    print("popups: ok")


if __name__ == "__main__":
    main()
