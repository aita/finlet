"""The inspector: what it chooses, what it tells, and that it leaves the program alone."""

import finlet as ui


def opened() -> ui.Inspector:
    i = ui.inspect()
    assert i is not None
    return i


def told(i: ui.Inspector, name: str) -> tuple[str, str]:
    for n, value, source in i.report.lines:
        if n == name:
            return value, source
    return "", ""


def test_inspect() -> None:
    app = ui.TestApp(800.0, 600.0)
    presses: list[int] = []
    button = ui.Button("Save", lambda: presses.append(1))
    button.options(margin=4.0)
    label = ui.Label("Name")
    box = ui.VBox().options(x=500.0, y=300.0, width=200.0, height=120.0)
    box.add(label, button)
    app.root.add_child(box)
    app.frame()
    before = app.triangles()

    i = opened()
    app.frame()
    assert i.picking and told(i, "")[0] == "Point at a control"
    x, y, w, h = button.window_rect
    app.pointer("move", x + 5.0, y + 5.0)
    app.frame()
    assert i.target == button.id and not button.hovered
    assert told(i, "control")[0] == "Button" and told(i, "class")[0] == "Button"
    assert told(i, "margin") == ("4 4 4 4", "own")
    assert told(i, "size")[0].startswith("192 x "), told(i, "size")[0]
    app.pointer("move", label.window_rect[0] + 2.0, label.window_rect[1] + 2.0)
    app.frame()
    assert i.target == label.id  # though the pointer goes through it

    # A press chooses, and does not press the button; then the program goes on as usual.
    app.click(x + 5.0, y + 5.0)
    assert i.target == button.id and not i.picking and len(presses) == 0
    app.click(x + 5.0, y + 5.0)
    app.frame()
    assert len(presses) == 1
    assert ":hover" in told(i, "control")[0]
    background, source = told(i, "background")
    assert background.startswith("#") and source.startswith("Button"), source

    i.to_parent()
    app.frame()
    assert i.target == box.id
    box.destroy()
    app.frame()
    assert told(i, "")[0] == "Point at a control"

    # Escape ends picking; the same call closes it.
    i.pick()
    app.key("escape")
    assert not i.picking and i.alive
    assert ui.inspect() is None
    app.frame()
    assert not i.alive and app.triangles() < before
    app.end()


def test_over_a_dialog() -> None:
    app = ui.TestApp(800.0, 600.0)
    closed: list[int] = []
    inside = ui.Button("Yes", lambda: closed.append(1))
    shade = ui.Panel()
    shade.modal = True
    shade.add_child(inside.options(x=600.0, y=400.0, width=80.0, height=30.0))
    shade.show_in(0)
    app.frame()
    i = opened()
    app.frame()
    app.click(620.0, 410.0)
    assert i.target == inside.id and len(closed) == 0
    app.click(620.0, 410.0)
    assert len(closed) == 1
    app.end()
    app = ui.TestApp()  # another program has none open
    assert opened().alive
    app.end()


def main() -> None:
    test_inspect()
    test_over_a_dialog()
    print("inspect: ok")


main()
