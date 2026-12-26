"""The widgets without a window: python tests/test_widgets.py, or compiled by Snakehead."""

import finlet as ui
from finlet.control import CTRL, PRIMARY, SHIFT

CMD = CTRL | PRIMARY


def test_tree() -> None:
    app = ui.TestApp(400.0, 300.0)
    a = ui.Button("a").options(grow=1.0)
    b = ui.Button("b", classes="primary").options(grow=2.0)
    row = ui.HBox(gap=10.0).options(anchor="full", padding=5.0).add(a, b)
    app.root.add(row)
    app.frame()
    assert a.x == 5.0 and row.width == 400.0 and b.x == a.x + a.width + 10.0
    assert a.window == 0 and a.shown and a.inside(app.root)
    b.remove()
    assert b.alive and b.window == -1 and row.children == [a]
    row.add_child(b, 0)
    app.frame()
    assert b.x == 5.0 and row.children == [b, a]
    row.destroy()
    assert not a.alive and not b.alive and app.root.children == []
    app.end()


def test_button() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    b = ui.Button("Press", lambda: heard.append("press"))
    app.root.add(ui.Center().options(anchor="full").add(b))
    app.click_on(b)
    assert heard == ["press"] and b.focused
    app.key("enter")
    assert heard == ["press", "press"]
    b.disabled = True
    app.click_on(b)
    assert len(heard) == 2
    assert app.triangles() > 0
    app.end()


def test_values() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    check = ui.Checkbox("Check", False, lambda on: heard.append(f"check {on}"))
    group = ui.RadioGroup("a", lambda v: heard.append(f"radio {v}"))
    one = ui.RadioButton("a", group)
    two = ui.RadioButton("b", group)
    slider = ui.Slider(0.0, 0.0, 10.0, 1.0, lambda v: heard.append(f"slider {v:.0f}"))
    slider.on_edit_begin = lambda: heard.append("begin")
    slider.on_edit_end = lambda: heard.append("end")
    app.root.add(ui.VBox(gap=4.0).options(anchor="full").add(check, one, two, slider))
    app.click_on(check)
    app.click_on(two)
    assert heard == ["check True", "radio b"] and check.checked
    heard.clear()
    x, y, w, h = slider.window_rect
    app.pointer("down", x + w * 0.5, y + h * 0.5)
    app.pointer("move", x + w + 50.0, y + h * 0.5)
    app.pointer("up", x + w + 50.0, y + h * 0.5)
    assert heard == ["begin", "slider 5", "slider 10", "end"], ", ".join(heard)
    app.key("left")
    assert slider.value == 9.0
    app.end()


def test_text() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    t = ui.TextInput(on_change=lambda s: heard.append(s), on_submit=lambda s: heard.append("=" + s))
    app.root.add(ui.VBox().options(anchor="full").add(t))
    app.click_on(t)
    app.type("a")
    app.type("b")
    app.type("日")
    assert t.text == "ab日" and heard == ["a", "ab", "ab日"]
    app.key("backspace")
    app.key("home")
    app.key("right", SHIFT)
    assert t.selection == (0, 1) and t.selected_text == "a"
    app.type("xyz w")
    assert t.text == "xyz wb" and t.caret == 5
    app.key("left", CMD)
    assert t.caret == 4
    app.key("z", CMD)
    assert t.text == "ab" and t.selection == (0, 1)
    app.key("y", CMD)
    assert t.text == "xyz wb"
    app.key("a", CMD)
    app.key("x", CMD)
    assert t.text == ""
    app.key("enter")
    assert heard[-1] == "="
    # An input method: what it composes shows, and comes in when it is decided.
    app.type("にほ", composing=True, cursor=2)
    assert t.composition == "にほ" and t.text == ""
    app.type("日本")
    assert t.composition == "" and t.text == "日本"
    t.max_length = 3
    app.type("語です")
    assert t.text == "日本語"
    app.end()


def test_lines() -> None:
    app = ui.TestApp()
    t = ui.TextInput("one\ntwo", multiline=True)
    app.root.add(ui.VBox().options(anchor="full").add(t))
    app.frame()
    assert t.grab_focus()
    t.select(1, 1)
    app.key("down")
    assert t.caret == 5
    app.key("end")
    app.key("enter")
    app.type("three")
    assert t.text == "one\ntwo\nthree"
    app.key("up")
    app.key("home")
    assert t.caret == 4
    app.end()


def test_numbers() -> None:
    app = ui.TestApp()
    heard: list[float] = []
    n = ui.NumberField(1.5, 0.0, 10.0, 0.5, 2, lambda v: heard.append(v))
    s = ui.SpinBox(3.0, 0.0, 5.0)
    app.root.add(ui.VBox().options(anchor="full").add(n, s))
    app.click_on(n)
    assert n.text == "1.50"
    app.key("up")
    assert n.value == 2.0 and heard == [2.0] and n.text == "2.00"
    n.select_all()
    app.type("7x")
    assert n.text == "7" and n.value == 7.0
    app.type("0")
    assert n.value == 7.0  # 70 is too much: not taken
    app.key("enter")
    assert n.text == "7.00"
    x, y, w, h = s.window_rect
    app.click(x + w - 10.0, y + h * 0.5)
    app.click(x + w - 10.0, y + h * 0.5)
    app.click(x + w - 10.0, y + h * 0.5)
    assert s.value == 5.0
    app.click(x + w - 30.0, y + h * 0.5)
    assert s.value == 4.0 and s.text == "4"
    app.end()


def test_held_spin_box() -> None:
    """What hears its steps may change the controls, itself too."""
    app = ui.TestApp()
    column = ui.VBox().options(anchor="full")
    s = ui.SpinBox(0.0, 0.0, 100.0)
    steps: list[float] = []

    def heard(v: float) -> None:
        steps.append(v)
        if v == 5.0:
            column.clear()
        else:
            column.add(ui.Label("more"))

    s.on_value = heard
    column.add(s)
    app.root.add(column)
    app.frame()
    x, y, w, h = s.window_rect
    app.pointer("move", x + w - 10.0, y + h * 0.5)
    app.pointer("down", x + w - 10.0, y + h * 0.5)
    for _i in range(12):
        app.frame(0.1)
    assert steps == [1.0, 2.0, 3.0, 4.0, 5.0] and not s.alive and column.children == []
    app.pointer("up", 0.0, 0.0)
    app.end()


def test_composing_ends_elsewhere() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    t = ui.TextInput("ab", on_change=lambda s: heard.append(s))
    other = ui.Button("other")
    app.root.add(ui.VBox().options(anchor="full").add(t, other))
    t.grab_focus()
    t.select(2, 2)
    app.type("にほ", composing=True, cursor=2)
    x, y, w, h = t.window_rect
    app.click(x + 3.0, y + h * 0.5)  # in the field: before all of it
    assert t.text == "abにほ" and t.composition == "" and heard == ["abにほ"]
    app.type("ん", composing=True, cursor=1)
    app.click_on(other)
    assert t.text == "んabにほ" and not t.focused and t.composition == ""
    t.grab_focus()
    app.type("x", composing=True, cursor=1)
    app.type("", composing=True)  # given up
    t.release_focus()
    app.frame()
    assert t.text == "んabにほ"
    app.end()


def main() -> None:
    test_composing_ends_elsewhere()
    test_held_spin_box()
    test_tree()
    test_button()
    test_values()
    test_text()
    test_lines()
    test_numbers()
    print("widgets: ok")


if __name__ == "__main__":
    main()
