"""`finlet.reload`: a program runs again when it is saved. (Only on CPython, so not a `test_`.)"""

import sys
import tempfile
from collections.abc import Callable, Generator
from pathlib import Path

import finlet as ui
from _finlet import lib
from finlet import reload
from finlet.app import App, Window, connect, windows
from finlet.control import Control, controls

PROGRAM = """
import finlet as ui
import part

def main():
    app = ui.App("Live", 400.0, 300.0)
    tabs = ui.Tabs()
    rows = ui.VBox().add(*[ui.Label(f"row {i}") for i in range(100)])
    tabs.add_page(ui.TabPage("One", ui.Label(part.TEXT)))
    tabs.add_page(ui.TabPage("Two", ui.Scroll(rows)))
    fold = ui.Collapsing("More", ui.Label("inside"))
    floor = ui.Panel().options(min_height=100.0)
    floor.add(ui.InnerWindow("W", ui.Label("w"), x=10.0, y=10.0, width=80.0, height=70.0))
    box = ui.VBox().options(anchor="full")
    app.root.add(box.add(tabs.options(grow=1.0, basis=0.0), fold, floor))
    ui.Shortcut("ctrl+k", app.quit)
    ui.every(1000.0, app.quit)
    ui.Bitmap(8, 8)
    app.run()

main()
"""

time = [0.0]
failed: list[Exception] = []
steps: list[Generator[None, None, None]] = []
toasts: list[tuple[str, Control]] = []
show_toast = reload.toast


def heard_toast(text: str, seconds: float) -> Control:
    toasts.append((text, show_toast(text, seconds)))
    return toasts[-1][1]


def open_test(
    self: App, title: str = "", width: float = 0.0, height: float = 0.0, *, renderer: str = ""
) -> None:
    connect()
    assert lib.fin_open_test(width, height, 1.0) != 0
    self.main = Window(0, title)


def step_test(self: App, wait: float = -1.0) -> bool:
    """A frame; one with time to wait is where the test's own steps go on."""
    time[0] += 0.016
    lib.fin_test_frame(time[0])
    if wait == 0.0:
        return True
    try:
        return next(steps[0], "over") is None
    except Exception as e:
        failed.append(e)
        return False


def find[T: Control](kind: type[T]) -> T:
    return next(c for c in controls.values() if isinstance(c, kind) and c.window == 0)


def texts() -> list[str]:
    return [c.text for c in controls.values() if isinstance(c, ui.Label)]


def run(folder: Path, script: Callable[[Path], Generator[None, None, None]]) -> None:
    (folder / "program.py").write_text(PROGRAM)
    (folder / "part.py").write_text("TEXT = 'first'\n")
    steps[:] = [script(folder)]
    sys.path.insert(0, str(folder))
    reload.Session(folder / "program.py").run()
    sys.path.remove(str(folder))
    sys.modules.pop("part", None)
    if failed:
        raise failed[0]
    assert next(steps[0], "over") == "over" and not windows and ui.App is App


def live(folder: Path) -> Generator[None, None, None]:
    yield
    assert "first" in texts()
    count = len(controls)
    # What the user chose stays; the code is new.
    find(ui.Tabs).choose(1)
    yield
    find(ui.Scroll).scroll_to(0.0, 120.0)
    find(ui.Collapsing).toggle()
    find(ui.InnerWindow).options(x=30.0, y=20.0)
    yield
    part = folder / "part.py"
    part.write_text("TEXT = 'second'\n")
    yield
    yield
    assert "second" in texts() and "first" not in texts() and len(controls) == count
    assert find(ui.Tabs).selected == 1 and find(ui.Scroll).scroll == (0.0, 120.0)
    assert find(ui.Collapsing).is_open and find(ui.InnerWindow).rect == (30.0, 20.0, 80.0, 70.0)
    # What they did not touch is as the new code has it, also after another run.
    program = folder / "program.py"
    program.write_text(PROGRAM.replace("width=80.0", "width=90.0").replace("x=10.0", "x=12.0"))
    find(ui.Collapsing).toggle()
    yield
    yield
    assert find(ui.InnerWindow).rect == (30.0, 20.0, 90.0, 70.0)
    assert not find(ui.Collapsing).is_open and find(ui.Tabs).selected == 1
    # Code that Python cannot read: the program goes on, and says it.
    before = find(ui.Tabs)
    part.write_text("TEXT = \n")
    yield
    yield
    assert before.alive and len(toasts) == 1
    assert toasts[0][0].startswith("part.py, line 1") and toasts[0][1].alive
    # An error while it starts is shown in the window, until the next save.
    part.write_text("TEXT = 1 / 0\n")
    yield
    yield
    assert any("ZeroDivisionError" in t for t in texts()) and not before.alive
    part.write_text("TEXT = 'third'\n")
    yield
    yield
    assert "third" in texts() and find(ui.Tabs).selected == 1 and len(controls) == count


def main() -> None:
    App.__init__ = open_test  # type: ignore[method-assign]
    App.step = step_test  # type: ignore[method-assign]
    reload.toast = heard_toast
    with tempfile.TemporaryDirectory() as folder:
        run(Path(folder), live)
    print("reload: ok")


if __name__ == "__main__":
    main()
