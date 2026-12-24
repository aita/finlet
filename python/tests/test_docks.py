"""Dock spaces, without a window."""

import finlet as ui


def drag(app: ui.TestApp, x0: float, y0: float, x1: float, y1: float) -> None:
    app.pointer("move", x0, y0)
    app.pointer("down", x0, y0)
    app.pointer("move", (x0 + x1) * 0.5, (y0 + y1) * 0.5)
    app.frame()
    app.pointer("move", x1, y1)
    app.frame()
    app.pointer("up", x1, y1)
    app.frame()


def tab_middle(docks: ui.DockSpace, panel: ui.DockPanel) -> tuple[float, float]:
    s = docks.stack_of(panel)
    assert s is not None
    x, w = s.tab_places()[s.panels.index(panel)]
    return s.to_window(x + 8.0, 12.0) if w > 0.0 else (0.0, 0.0)


def test_places() -> None:
    app = ui.TestApp(800.0, 600.0)
    center = ui.Panel()
    docks = ui.DockSpace(center).options(anchor="full")
    app.root.add(docks)
    app.frame()
    assert center.rect == (0.0, 0.0, 800.0, 600.0)
    a = docks.dock(ui.DockPanel("A", ui.Label("a")), "left")
    b = docks.dock(ui.DockPanel("B", ui.Label("b")), "right")
    c = docks.dock(ui.DockPanel("C", ui.Label("c")), "right")
    d = docks.dock(ui.DockPanel("D", ui.Label("d")), "bottom")
    e = docks.tab(ui.DockPanel("E", ui.Label("e")), a)
    app.frame()
    assert center.rect == (225.0, 0.0, 350.0, 435.0)
    sb, sc, sd = docks.stack_of(b), docks.stack_of(c), docks.stack_of(d)
    assert sb is not None and sc is not None and sd is not None
    assert sb.x == 580.0 and sb.y == 0.0 and abs(sb.height - 297.5) < 1.0
    assert sc.x == 580.0 and sd.rect == (225.0, 440.0, 350.0, 160.0)
    assert e.visible and not a.visible and len(docks.stacks) == 4
    # The lines: of a side, and between two stacks of one.
    drag(app, 222.0, 100.0, 272.0, 100.0)
    assert abs(docks.side_size("left") - 270.0) < 0.01 and abs(center.x - 275.0) < 0.01
    drag(app, 577.0, 100.0, 527.0, 100.0)
    assert abs(docks.side_size("right") - 270.0) < 0.01
    before = sb.height
    y = sb.height + 2.0
    drag(app, 700.0, y, 700.0, y + 60.0)
    assert abs(sb.height - before - 60.0) < 1.5
    app.end()


def test_moving() -> None:
    app = ui.TestApp(800.0, 600.0)
    heard: list[int] = []
    docks = ui.DockSpace(ui.Panel()).options(anchor="full")
    docks.on_change = lambda: heard.append(1)
    app.root.add(docks)
    a = docks.dock(ui.DockPanel("A", ui.Label("a")), "left")
    b = docks.dock(ui.DockPanel("B", ui.Label("b"), closable=True), "right")
    app.frame()
    # Off its side: it floats, and its stack is gone.
    x, y = tab_middle(docks, a)
    drag(app, x, y, 400.0, 300.0)
    s = docks.stack_of(a)
    assert s is not None and s.floating and docks.floats == [s] and docks.sides[0] == []
    assert s.x == 360.0 and heard == [1] and a.shown
    # By its only tab, and by its corner.
    x, y = tab_middle(docks, a)
    drag(app, x, y, x + 20.0, y + 30.0)
    assert s.x == 380.0 and docks.stack_of(a) is s
    w, h = s.width, s.height
    drag(app, s.x + w - 5.0, s.y + h - 5.0, s.x + w + 15.0, s.y + h + 5.0)
    assert abs(s.width - w - 20.0) < 0.01 and abs(s.height - h - 10.0) < 0.01
    # Over another's tabs: a tab there. While it moves, the place shows.
    x, y = tab_middle(docks, a)
    app.pointer("move", x, y)
    app.pointer("down", x, y)
    app.pointer("move", 700.0, 10.0)
    app.frame()
    assert docks.mark.visible and docks.mark.x == 580.0
    app.pointer("up", 700.0, 10.0)
    app.frame()
    sb = docks.stack_of(b)
    assert sb is not None and docks.stack_of(a) is sb and sb.panels == [b, a] and docks.floats == []
    assert not docks.mark.visible and a.visible and not b.visible
    # To the lower half of a stack, then to an edge without one.
    x, y = tab_middle(docks, a)
    drag(app, x, y, 600.0, 550.0)
    assert len(docks.sides[1]) == 2 and docks.sides[1][1].panels == [a]
    x, y = tab_middle(docks, a)
    drag(app, x, y, 300.0, 595.0)
    assert len(docks.sides[3]) == 1 and docks.sides[3][0].panels == [a]
    # Its cross closes it; `show` brings it back to its side.
    n = len(heard)
    tx, tw = docks.sides[1][0].tab_places()[0]
    app.click(580.0 + tx + tw - 10.0, 12.0)
    assert docks.closed == [b] and docks.sides[1] == [] and len(heard) == n + 1
    assert docks.find("B") is b
    docks.show(b)
    app.frame()
    assert docks.closed == [] and docks.sides[1][0].panels == [b] and b.shown
    # The arrow folds it.
    app.click(790.0, 12.0)
    assert docks.sides[1][0].collapsed and docks.sides[1][0].height == 28.0 and not b.shown
    app.click(790.0, 12.0)
    assert b.shown
    app.end()


def test_layouts() -> None:
    app = ui.TestApp(800.0, 600.0)
    docks = ui.DockSpace().options(anchor="full")
    app.root.add(docks)
    a = docks.dock(ui.DockPanel("A one", key="a 1"), "left")
    b = docks.tab(ui.DockPanel("B"), a)
    c = docks.float_panel(ui.DockPanel("C"), 300.0, 100.0)
    d = docks.dock(ui.DockPanel("D"), "top")
    docks.close(d)
    docks.set_side_size("left", 150.0)
    app.frame()
    text = docks.save_layout()
    docks.dock(a, "right")
    docks.dock(c, "bottom")
    docks.close(b)
    docks.show(d)
    app.frame()
    assert docks.save_layout() != text
    assert docks.load_layout(text)
    app.frame()
    assert docks.save_layout() == text
    s = docks.stack_of(a)
    assert s is not None and s.panels == [a, b] and s.width == 150.0 and b.visible
    assert docks.closed == [d] and docks.floats[0].panels == [c]
    # What is no layout changes nothing; unknown names are passed over.
    for bad in (
        "",
        "docks 2\n",
        "docks 1\npanel a\n",
        "docks 1\nstack left x\n",
        "docks 1\nwhat\n",
    ):
        assert not docks.load_layout(bad)
    assert docks.save_layout() == text
    assert docks.load_layout("docks 1\nstack right 0 7 1.0\npanel gone\npanel B\n")
    app.frame()
    assert docks.sides[1][0].panels == [b] and b.shown and len(docks.closed) == 3
    app.end()


def test_cancel() -> None:
    app = ui.TestApp(800.0, 600.0)
    docks = ui.DockSpace(ui.Panel()).options(anchor="full")
    app.root.add(docks)
    a = docks.dock(ui.DockPanel("A"), "left")
    docks.dock(ui.DockPanel("B"), "right")
    app.frame()
    x, y = tab_middle(docks, a)
    app.pointer("move", x, y)
    app.pointer("down", x, y)
    app.pointer("move", 400.0, 300.0)
    app.pointer("move", 2.0, 300.0)
    assert docks.mark.visible and docks.target_kind == "side"
    s = docks.stack_of(a)
    assert s is not None
    s.disabled = True  # (takes the pointer from it)
    app.frame()
    app.pointer("up", 2.0, 300.0)
    s.disabled = False
    app.frame()
    assert not docks.mark.visible and docks.target_kind == "" and not s.moving
    x, y = tab_middle(docks, a)
    app.click(x, y)
    assert docks.stack_of(a) is s and s.floating
    app.end()


def test_odd_layouts() -> None:
    app = ui.TestApp(800.0, 600.0)
    docks = ui.DockSpace().options(anchor="full")
    app.root.add(docks)
    a = docks.dock(ui.DockPanel("same"), "left")
    b = docks.dock(ui.DockPanel("same"), "left")
    c = docks.dock(ui.DockPanel("C", key="c\u2028\x0c d"), "right")
    app.frame()
    s = docks.stack_of(a)
    assert s is not None
    s.weight = 0.00001
    text = docks.save_layout()
    assert docks.load_layout(text) and docks.save_layout() == text
    assert docks.closed == [] and docks.stack_of(a) is not docks.stack_of(b)
    s = docks.stack_of(c)
    assert s is not None and s in docks.sides[1]
    assert docks.load_layout(text.replace("\n", "\r\n")) and docks.save_layout() == text
    for bad in (
        "size left nan",
        "size left inf",
        "stack left 0 0 nan",
        "float 0 0 nan 0.0 10.0 10.0",
        "float 0 0 0.0 0.0 inf 10.0",
    ):
        assert not docks.load_layout("docks 1\n" + bad + "\n")
    assert docks.save_layout() == text
    refused = False
    try:
        ui.DockPanel("a\rb")
    except ValueError:
        refused = True
    assert refused
    app.end()


def main() -> None:
    test_cancel()
    test_odd_layouts()
    test_places()
    test_moving()
    test_layouts()
    print("docks: ok")


if __name__ == "__main__":
    main()
