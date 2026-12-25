"""Actions and the history of a program, without a window."""

import finlet as ui
from finlet.control import CTRL, PRIMARY, SHIFT
from finlet.popup import MenuPanel

CMD = CTRL | PRIMARY


class Pad:
    """A program's state: a number, whose changes can be undone."""

    def __init__(self) -> None:
        self.value = 0
        self.history = ui.History()

    def set(self, value: int) -> None:
        self.value = value

    def step(self, value: int, *, merge: str = "") -> None:
        old = self.value
        self.value = value
        self.history.add(f"to {value}", lambda: self.set(old), lambda: self.set(value), merge=merge)


def test_action_shows_everywhere() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    state = {"open": False, "grid": False}

    def grid() -> None:
        state["grid"] = not state["grid"]
        heard.append("grid")

    save = ui.Action(
        "Save", lambda: heard.append("save"), shortcut="ctrl+s", enabled_when=lambda: state["open"]
    )
    show = ui.Action("Grid", grid, checked_when=lambda: state["grid"])
    bar = ui.MenuBar()
    title = bar.add_menu("File", [save, ui.separator(), show])
    save_button = save.button()
    grid_button = show.button(ui.PictureButton(ui.Bitmap(8, 8)))
    app.root.add(ui.VBox(align="start").options(width=300.0).add(bar, save_button, grid_button))
    app.frame()
    assert save_button.disabled and save_button.text == "Save"
    assert save_button.tooltip == "Save (Ctrl+S)" and grid_button.tooltip == "Grid"
    app.key("s", CMD)
    app.click_on(save_button)
    assert len(heard) == 0
    state["open"] = True
    app.frame()
    assert not save_button.disabled
    app.key("s", CMD)
    app.click_on(save_button)
    assert heard == ["save", "save"], ", ".join(heard)
    app.click_on(grid_button)
    assert grid_button.checked and show.checked
    # The menu asks when it opens.
    state["open"] = False
    app.click_on(title)
    layer = bar.layer
    assert layer is not None
    panel = layer.panels[0]
    assert isinstance(panel, MenuPanel)
    assert panel.lines[0].disabled and panel.lines[1].item.checked
    app.click_on(panel.lines[1])
    assert heard[-1] == "grid" and not grid_button.checked and bar.layer is None
    # A button that is gone is forgotten.
    save_button.destroy()
    app.frame()
    app.end()


def test_action_by_hand() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    cut = ui.Action("Cut", lambda: heard.append("cut"), shortcut="f6", enabled=False)
    b = cut.button()
    app.root.add(b)
    keys = cut.listen()
    app.key("f6")
    assert len(heard) == 0 and b.disabled and not cut.run()
    cut.enabled = True
    cut.text = "Cut out"
    app.frame()
    assert not b.disabled and b.text == "Cut out" and b.tooltip == "Cut out (F6)"
    app.key("f6")
    assert heard == ["cut"]
    keys.remove()
    app.key("f6")
    assert heard == ["cut"] and cut.run() and len(heard) == 2
    app.end()


def test_history() -> None:
    pad = Pad()
    h = pad.history
    heard: list[int] = []
    h.on_change = lambda: heard.append(pad.value)
    assert not h.can_undo and not h.can_redo and h.undo_text == "" and not h.modified
    h.undo()
    h.redo()
    pad.step(1)
    pad.step(2)
    h.do("three", lambda: pad.set(3), lambda: pad.set(2))
    assert pad.value == 3 and h.undo_text == "three" and h.modified
    h.undo()
    h.undo()
    assert pad.value == 1 and h.undo_text == "to 1" and h.redo_text == "to 2"
    h.redo()
    assert pad.value == 2 and heard == [1, 2, 3, 2, 1, 2]
    pad.step(9)  # what was undone is gone
    assert not h.can_redo
    h.undo()
    assert pad.value == 2
    h.clear()
    assert not h.can_undo and not h.can_redo and not h.modified


def test_history_saved() -> None:
    pad = Pad()
    h = pad.history
    h.limit = 2
    pad.step(1)
    h.mark_saved()
    assert not h.modified
    pad.step(2)
    assert h.modified
    h.undo()
    assert not h.modified
    h.undo()
    pad.step(5)  # the saved state cannot come back
    assert h.modified
    h.undo()
    assert h.modified
    h.clear()
    pad.step(1)
    pad.step(2)
    pad.step(3)  # over the limit: the start is out of reach
    h.undo()
    h.undo()
    assert not h.can_undo and pad.value == 1 and h.modified


def test_history_merges() -> None:
    pad = Pad()
    h = pad.history
    for v in range(1, 6):
        pad.step(v, merge="drag")
    h.seal()
    pad.step(6, merge="drag")
    pad.step(7, merge="other")
    h.mark_saved()
    pad.step(8, merge="other")  # what was saved stays a step
    h.undo()
    assert pad.value == 7 and not h.modified
    h.undo()
    h.undo()
    assert pad.value == 5
    h.undo()
    assert pad.value == 0 and not h.can_undo
    h.redo()
    assert pad.value == 5


def test_history_groups() -> None:
    pad = Pad()
    h = pad.history
    h.begin("Paste")
    pad.step(1)
    h.begin("inside")
    pad.step(2)
    h.end()
    assert not h.can_undo
    h.end()
    h.begin("nothing")
    h.end()
    assert h.undo_text == "Paste"
    h.undo()
    assert pad.value == 0 and not h.can_undo
    h.redo()
    assert pad.value == 2
    failed = False
    try:
        h.end()
    except RuntimeError:
        failed = True
    assert failed
    # What an undo changes is no step.
    h.clear()
    h.add("odd", lambda: pad.step(50), lambda: pad.step(60))
    h.undo()
    assert pad.value == 50 and not h.can_undo and h.can_redo


def test_history_actions() -> None:
    app = ui.TestApp()
    pad = Pad()
    undo = pad.history.undo_action()
    redo = pad.history.redo_action()
    bar = ui.MenuBar()
    bar.add_menu("Edit", [undo, redo])
    b = undo.button()
    app.root.add(ui.VBox(align="start").add(bar, b))
    app.frame()
    assert b.disabled and b.text == "Undo"
    pad.step(4)
    app.frame()
    assert not b.disabled and b.text == "Undo to 4"
    app.key("z", CMD)
    assert pad.value == 0 and b.disabled and b.text == "Undo"
    app.key("z", CMD | SHIFT)
    assert pad.value == 4
    # One step for a slider's drag.
    pad.history.clear()
    s = ui.Slider(0.0, 0.0, 10.0, 1.0, lambda v: pad.step(round(v), merge="slider"))
    s.on_edit_end = lambda: pad.history.seal()
    app.root.add(s.options(x=0.0, y=200.0, width=200.0, height=20.0))
    app.frame()
    pad.value = 0
    app.pointer("down", 40.0, 210.0)
    app.pointer("move", 100.0, 210.0)
    app.pointer("move", 160.0, 210.0)
    app.pointer("up", 160.0, 210.0)
    assert pad.value > 5
    app.key("z", CMD)
    assert pad.value == 0 and not pad.history.can_undo
    app.end()


def main() -> None:
    test_action_shows_everywhere()
    test_action_by_hand()
    test_history()
    test_history_saved()
    test_history_merges()
    test_history_groups()
    test_history_actions()
    print("actions: ok")


if __name__ == "__main__":
    main()
