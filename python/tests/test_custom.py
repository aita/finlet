"""A widget and a theme of a program's own, as docs/python.md shows them."""

import finlet as ui


class Meter(ui.Control):
    def __init__(self, value: float) -> None:
        super().__init__(type_name="Meter")
        self.value = value
        self.lost = False

    def content_size(self, width: float) -> tuple[float, float]:
        return 120.0, 16.0

    def draw(self, p: ui.Painter) -> None:
        p.rect(0.0, 0.0, self.width, self.height, 0x202020FF, 8.0)
        p.rect(0.0, 0.0, self.width * self.value, self.height, 0x4D9DE0FF, 8.0)

    def ui_event(self, e: ui.UIEvent) -> bool:
        if e.kind in ("down", "drag"):
            self.value = min(max(e.x / self.width, 0.0), 1.0)
            return True
        if e.kind == "blur":
            self.lost = True
        return False


class LoudButton(ui.Button):
    def __init__(self, text: str) -> None:
        super().__init__(text)
        self.presses = 0

    def press(self) -> None:
        self.presses += 1
        super().press()


class DottedButton(ui.Button):
    """What it has of its own is beside what a button does."""

    def __init__(self, text: str) -> None:
        super().__init__(text)
        self.drawn = 0
        self.kinds: list[str] = []

    def content_size(self, width: float) -> tuple[float, float]:
        w, h = super().content_size(width)
        return w + 30.0, h

    def draw(self, p: ui.Painter) -> None:
        self.drawn += 1
        super().draw(p)
        p.circle(self.width - 12.0, self.height * 0.5, 4.0, ui.rgb(255, 0, 0))

    def ui_event(self, e: ui.UIEvent) -> bool:
        self.kinds.append(e.kind)
        return super().ui_event(e)


def test_over_a_widget() -> None:
    app = ui.TestApp()
    pressed: list[str] = []
    plain = ui.Button("Button")
    mine = DottedButton("Button")
    mine.on_press = lambda: pressed.append("mine")
    app.root.add(ui.VBox(align="start").options(anchor="full").add(plain, mine))
    app.frame()
    assert mine.width == plain.width + 30.0 and mine.height == plain.height
    assert mine.drawn == 1
    app.click_on(mine)
    assert pressed == ["mine"] and "click" in mine.kinds

    # Without a place in a window the user's part can be played, too.
    on: list[bool] = []
    s = ui.Selectable("line", on_change=lambda v: on.append(v))
    s.press()
    c = ui.Checkbox("box", on_change=lambda v: on.append(v))
    c.mixed = True
    c.toggle()
    assert on == [True, True] and s.checked and c.checked and not c.mixed

    # What is gone takes nothing, and says so to nobody.
    plain.destroy()
    plain.text = "gone"
    assert plain.text == ""
    label = ui.Label("text", align="right")
    try:
        label.align = "up"
        raise AssertionError("no error")
    except ValueError as e:
        assert "Label.align" in str(e), str(e)
    assert label.align == "right"
    app.end()


def test_custom() -> None:
    app = ui.TestApp()
    m = Meter(0.5)
    b = LoudButton("Loud")
    app.root.add(ui.VBox(align="start").options(anchor="full").add(m, b))
    app.frame()
    assert m.width == 120.0 and m.height == 16.0
    app.click(30.0, 8.0)
    assert m.value == 0.25
    m.focusable = True
    assert m.grab_focus()
    app.click_on(b)
    assert m.lost and b.presses == 1
    app.end()


def test_theme() -> None:
    app = ui.TestApp()
    theme = ui.parse_theme(
        """{
        "format": "finlet.theme", "version": 1,
        "rules": {
            "Button": {"radius": 12, "background": "#335577"},
            "Button.danger:hover": {"background": "#cc3333"},
            "Meter": {"background": "#000000"}
        }
    }""",
        ui.default_theme(),
    )
    ui.set_theme(theme)
    b = ui.Button("x", classes="danger")
    app.root.add(b)
    app.frame()
    assert b.style_number("radius") == 12.0 and b.style_color("background") == 0x335577FF
    app.pointer("move", 3.0, 3.0)
    assert b.style_color("background") == 0xCC3333FF
    b.set_number("radius", 4.0)
    assert b.style_number("radius") == 4.0
    b.clear_style("radius")
    assert b.style_number("radius") == 12.0
    failed = False
    try:
        ui.parse_theme("{")
    except ValueError:
        failed = True
    assert failed
    app.end()


def test_timers() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    t = ui.every(1.0, lambda: heard.append("every"))
    ui.after(1.5, lambda: heard.append("after"))
    app.frame(0.5)
    assert len(heard) == 0
    app.frame(0.6)
    app.frame(0.5)
    assert heard == ["every", "after"]
    t.stop()
    app.frame(5.0)
    assert len(heard) == 2
    fired: list[int] = []
    s = ui.Shortcut("ctrl+shift+z", lambda: fired.append(1))
    app.key("z", 1 | 2 | 16)
    app.key("z", 2 | 16)
    s.remove()
    app.key("z", 1 | 2 | 16)
    assert fired == [1]
    app.end()


class Rude(ui.Control):
    """Tries to destroy another control in its draw."""

    def __init__(self, other: ui.Control) -> None:
        super().__init__()
        self.other = other
        self.errors = 0

    def draw(self, p: ui.Painter) -> None:
        try:
            self.other.destroy()
        except RuntimeError:
            self.errors += 1
        try:
            self.other.remove()
        except RuntimeError:
            self.errors += 1


def test_no_changes_in_draw() -> None:
    app = ui.TestApp()
    other = ui.Panel()
    rude = Rude(other)
    app.root.add(rude, other)
    app.frame()
    assert rude.errors >= 2 and other.alive and other.parent is not None
    rude.destroy()
    other.destroy()
    assert not other.alive and app.root.children == []
    app.end()


def test_files() -> None:
    app = ui.TestApp()
    heard: list[str] = []

    def outside(paths: list[str]) -> None:
        heard.append("root " + " ".join(paths))

    def inside(paths: list[str]) -> None:
        heard.append("box " + " ".join(paths))

    box = ui.Panel().add(ui.Label("here"))
    app.root.add(box.options(x=10.0, y=10.0, width=100.0, height=100.0))
    app.frame()
    assert not app.files(20.0, 20.0) and not app.files(20.0, 20.0, ["/a"])
    app.root.on_files = outside
    box.on_files = inside
    assert app.files(20.0, 20.0) and len(heard) == 0
    assert app.files(20.0, 20.0, ["/a b.png", "/絵.png"])
    assert app.files(200.0, 200.0, ["/c"])
    assert heard == ["box /a b.png /絵.png", "root /c"], ", ".join(heard)
    app.end()


def main() -> None:
    test_files()
    test_no_changes_in_draw()
    test_custom()
    test_over_a_widget()
    test_theme()
    test_timers()
    print("custom: ok")


if __name__ == "__main__":
    main()
