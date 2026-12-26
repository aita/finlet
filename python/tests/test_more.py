"""Numbers to drag, tables, plots and the other widgets of tools, without a window."""

import math
from collections.abc import Callable

import finlet as ui
from finlet.choices import days_of, weekday_of
from finlet.control import ALT, SHIFT
from finlet.plot import cut_line, tick_step, tick_text, ticks


def near(a: float, b: float, by: float = 0.001) -> bool:
    return abs(a - b) <= by


def test_drag_number() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    n = ui.DragNumber(5.0, 0.0, 100.0, 0.5, 1, lambda v: heard.append(f"{v:.1f}"), suffix=" m")
    n.on_edit_begin = lambda: heard.append("begin")
    n.on_edit_end = lambda: heard.append("end")
    app.root.add(n.options(x=10.0, y=10.0, width=100.0))
    app.frame()
    assert n.shown_text == "5.0 m"
    app.pointer("down", 50.0, 20.0)
    app.pointer("move", 60.0, 20.0)
    assert n.value == 10.0
    app.pointer("move", 70.0, 20.0, mods=SHIFT)
    assert n.value == 60.0
    app.pointer("move", 80.0, 20.0, mods=ALT)
    assert n.value == 60.5
    app.pointer("move", 900.0, 20.0)
    app.pointer("up", 900.0, 20.0)
    app.frame()
    assert n.value == 100.0 and not n.typing
    assert heard[0] == "begin" and heard[-1] == "end" and heard.count("begin") == 1
    # A click types.
    app.click(50.0, 20.0)
    assert n.typing and n.focused
    app.type("42.5")
    app.key("enter")
    assert n.value == 42.5 and not n.typing
    app.key("up")
    assert n.value == 43.0
    app.key("enter")
    assert n.typing
    app.end()


def test_vectors() -> None:
    app = ui.TestApp()
    heard: list[list[float]] = []
    v = ui.VectorField([1.0, 2.0, 3.0], lambda x: heard.append(x), speed=1.0)
    a = ui.AngleField(math.pi / 2.0, lambda x: heard.append([x]))
    app.root.add(ui.VBox().options(width=300.0).add(v, a))
    app.frame()
    assert v.fields[1].shown_text == "Y 2.00" and a.shown_text == "90.0°"
    x, y, w, h = v.fields[1].window_rect
    app.pointer("down", x + 20.0, y + 5.0)
    app.pointer("move", x + 25.0, y + 5.0)
    app.pointer("up", x + 25.0, y + 5.0)
    assert v.values == [1.0, 7.0, 3.0] and heard[-1] == [1.0, 7.0, 3.0]
    a.grab_focus()
    app.key("up")
    assert near(a.angle, math.radians(91.0)) and near(heard[-1][0], a.angle)
    v.values = [0.0, 0.0, 0.0]
    assert v.values == [0.0, 0.0, 0.0] and len(heard) == 2
    app.end()


def test_sliders() -> None:
    app = ui.TestApp()
    up = ui.Slider(0.0, 0.0, 1.0, vertical=True)
    log = ui.Slider(1.0, 1.0, 10000.0, logarithmic=True)
    pair = ui.RangeSlider(2.0, 8.0, 0.0, 10.0, 1.0)
    app.root.add(
        up.options(x=0.0, y=0.0, width=20.0, height=120.0),
        log.options(x=50.0, y=0.0, width=220.0, height=20.0),
        pair.options(x=50.0, y=50.0, width=220.0, height=20.0),
    )
    app.click(10.0, 10.0)
    assert up.value == 1.0
    app.click(10.0, 60.0)
    assert near(up.value, 0.5)
    app.click(160.0, 10.0)
    assert near(log.value, 100.0) and near(log.fraction, 0.5)
    app.click(80.0, 60.0)  # nearer to the lower end
    assert (pair.low, pair.high) == (1.0, 8.0)
    app.pointer("down", 240.0, 60.0)
    app.pointer("move", 60.0, 60.0)  # not past the other one
    app.pointer("up", 60.0, 60.0)
    assert (pair.low, pair.high) == (1.0, 1.0)
    app.key("right")
    assert (pair.low, pair.high) == (1.0, 2.0)
    failed = False
    try:
        ui.Slider(1.0, 0.0, 10.0, logarithmic=True)
    except ValueError:
        failed = True
    assert failed
    app.end()


def test_small_ones() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    check = ui.Checkbox("some", False, lambda on: heard.append(f"check {on}"))
    check.mixed = True
    link = ui.Link("link", lambda: heard.append("link"))
    line = ui.Selectable("line", False, lambda on: heard.append(f"line {on}"))
    arrow = ui.ArrowButton("left", lambda: heard.append("arrow"))
    picture = ui.PictureButton(ui.Bitmap(16, 16), lambda: heard.append("picture"), text="p")
    spinner = ui.Spinner()
    app.root.add(
        ui.VBox(align="start").add(
            check, link, line, arrow, picture, spinner, ui.Bullet("dot"),
            ui.ProgressBar(0.5, "half"), ui.ProgressBar(busy=True), ui.Separator(text="Title"),
        )
    )  # fmt: skip
    pressed: list[ui.Control] = [check, link, line, arrow, picture]
    for c in pressed:
        app.click_on(c)
    assert heard == ["check True", "link", "line True", "arrow", "picture"], ", ".join(heard)
    assert not check.mixed and line.checked and app.triangles() > 100
    app.end()


def test_collapsing() -> None:
    app = ui.TestApp()
    inside = ui.Label("inside")
    heard: list[bool] = []
    fold = ui.Collapsing("More", inside, on_change=lambda on: heard.append(on))
    below = ui.Label("below")
    app.root.add(ui.VBox().options(width=200.0).add(fold, below))
    app.frame()
    y = below.y
    assert not inside.shown
    app.click_on(fold.header)
    app.frame()
    assert fold.is_open and inside.shown and below.y > y and heard == [True]
    app.key("left")
    assert not fold.is_open and heard == [True, False]
    fold.is_open = True
    fold.text = "Less"
    app.frame()
    assert inside.shown and heard == [True, False] and fold.body.children == [inside]
    app.end()


def test_inner_window() -> None:
    app = ui.TestApp(400.0, 300.0)
    heard: list[str] = []
    a = ui.InnerWindow("A", ui.Label("one"), x=10.0, y=10.0, on_close=lambda: heard.append("close"))
    b = ui.InnerWindow("B", ui.Label("two"), x=60.0, y=20.0, width=150.0, height=100.0)
    app.root.add(a, b)
    app.frame()
    assert b.z_index > a.z_index and b.rect == (60.0, 20.0, 150.0, 100.0)
    app.click(20.0, 60.0)
    top = b.bar_height
    app.pointer("down", 150.0, 20.0 + top * 0.5)
    app.pointer("move", 180.0, 60.0 + top * 0.5)
    app.pointer("up", 180.0, 60.0 + top * 0.5)
    app.frame()
    assert (b.x, b.y) == (90.0, 60.0)
    x, y, w, h = b.window_rect
    app.pointer("down", x + w - 5.0, y + h - 5.0)
    app.pointer("move", x + w + 15.0, y + h + 5.0)
    app.pointer("up", x + w + 15.0, y + h + 5.0)
    app.frame()
    assert (b.width, b.height) == (170.0, 110.0)
    app.click(b.x + b.width - 20.0, y + top * 0.5)
    app.frame()
    assert b.folded and b.height == top and b.width == 170.0
    b.fold(False)
    app.frame()
    assert b.height == 110.0
    app.pointer("down", 92.0, 120.0)  # its left side; the right one stays
    app.pointer("move", 82.0, 120.0)
    app.pointer("up", 82.0, 120.0)
    app.frame()
    assert (b.x, b.width, b.height) == (80.0, 180.0, 110.0)
    app.click(a.x + a.width - 12.0, a.y + 10.0)
    assert heard == ["close"] and a.z_index > b.z_index
    # A drag that ends a second click only moves it.
    app.frame(1.0)
    app.click(a.x + 20.0, a.y + 10.0)
    app.pointer("down", a.x + 20.0, a.y + 10.0)
    app.pointer("move", a.x + 23.0, a.y + 40.0)
    app.pointer("up", a.x + 20.0, a.y + 10.0)
    assert not a.folded
    # However often they are raised, the last one is in front.
    for _ in range(900):
        b.bring_to_front()
        assert b.z_index > a.z_index
        a.bring_to_front()
        assert a.z_index > b.z_index
    assert a.z_index <= 801
    app.end()


def test_inner_window_stays_inside() -> None:
    app = ui.TestApp(400.0, 300.0)
    floor = ui.Control(50.0, 40.0, 300.0, 200.0)
    w = ui.InnerWindow("W", ui.Label("one"), x=250.0, y=20.0, width=120.0, height=80.0)
    app.root.add(floor.add(w))
    app.frame()
    assert w.rect == (180.0, 20.0, 120.0, 80.0)  # put where there is no room for it
    for to_x, to_y, x, y in (
        (900.0, 900.0, 180.0, 120.0),
        (-900.0, -900.0, 0.0, 0.0),
        (390.0, 50.0, 180.0, 0.0),
    ):
        left, up = w.window_rect[0], w.window_rect[1]
        app.pointer("down", left + 20.0, up + 10.0)
        app.pointer("move", to_x, to_y)
        app.pointer("up", to_x, to_y)
        app.frame()
        assert w.rect == (x, y, 120.0, 80.0)
    # Its sides stop at the control's.
    w.options(x=100.0, y=60.0)
    app.frame()
    w.pull(1, 1, 500.0, 500.0)
    app.frame()
    assert w.rect == (100.0, 60.0, 200.0, 140.0)
    w.pull(-1, -1, -500.0, -500.0)
    app.frame()
    assert w.rect == (0.0, 0.0, 300.0, 200.0)
    # The control gets smaller, and then too small for it.
    w.resize(120.0, 80.0)
    w.options(x=180.0, y=120.0)
    app.frame()
    floor.resize(200.0, 150.0)
    app.frame()
    assert w.rect == (80.0, 70.0, 120.0, 80.0)
    floor.resize(90.0, 50.0)
    app.frame()
    assert w.rect == (0.0, 0.0, 120.0, 80.0)
    # Folded at the bottom, and shown again.
    floor.resize(300.0, 200.0)
    w.fold(True)
    w.options(y=200.0 - w.bar_height)
    app.frame()
    assert w.y == 200.0 - w.bar_height
    w.fold(False)
    app.frame()
    assert w.rect == (0.0, 120.0, 120.0, 80.0)
    # Folded before anything was laid out, it keeps its width.
    early = ui.InnerWindow("E", ui.Label("three"), width=110.0, height=70.0)
    early.fold(True)
    floor.add(early)
    app.frame()
    assert early.width == 110.0 and early.folded and early.open_size == (110.0, 70.0)
    early.fold(False)
    app.frame()
    assert early.height == 70.0
    # In a row it has no place of its own.
    row = ui.HBox().options(min_width=50.0)
    row.add(ui.InnerWindow("R", ui.Label("two"), width=90.0))
    app.root.add(row)
    app.frame()
    app.end()


def test_zoom_view() -> None:
    app = ui.TestApp(400.0, 300.0)
    heard: list[str] = []
    b = ui.Button("b", lambda: heard.append("press")).options(min_width=40.0, min_height=30.0)
    box = ui.VBox(align="start").add(b)
    v = ui.ZoomView(box)
    app.root.add(v.options(anchor="full"))
    app.frame()
    v.zoom_at(2.0, 0.0, 0.0)
    v.move_view(100.0, 50.0)
    app.frame()
    assert b.window_rect == (100.0, 50.0, 80.0, 60.0)
    app.click(170.0, 100.0)
    assert heard == ["press"]
    app.pointer("down", 300.0, 200.0)
    app.pointer("move", 310.0, 220.0)
    app.pointer("up", 310.0, 220.0)
    assert (v.view_x, v.view_y) == (110.0, 70.0)
    app.pointer("wheel", 110.0, 70.0, wheel=1.0)
    assert v.zoom > 2.0 and near(v.view_x, 110.0, 0.01)
    v.most = 3.0
    v.zoom_at(50.0, 0.0, 0.0)
    assert v.zoom == 3.0 and v.content is box and box.alive
    app.end()


def test_table() -> None:
    app = ui.TestApp(400.0, 200.0)
    names = ["pear", "Apple", "fig", "Banana"]
    sizes = [30.0, 200.0, 4.0, 100.0]
    heard: list[str] = []

    def rename(row: int, text: str) -> None:
        names[row] = text
        heard.append(f"{row}={text}")

    name = ui.Column("Name", lambda i: names[i], 100.0, on_edit=rename)
    size = ui.Column("Size", lambda i: f"{sizes[i]:.0f}", 60.0, key=lambda i: sizes[i])
    note = ui.Column("Note", lambda i: "x", 50.0, grow=1.0)
    t = ui.Table(
        [name, size, note],
        4,
        on_select=lambda i: heard.append(f"s{i}"),
        on_activate=lambda i: heard.append(f"a{i}"),
    )
    app.root.add(t.options(anchor="full"))
    app.frame()
    assert [w for c, x, w in t.places()] == [100.0, 60.0, 398.0 - 160.0]
    top = t.header_height
    app.click(20.0, 10.0)
    assert t.order == [1, 3, 2, 0] and t.sort_column is name
    app.click(20.0, top + 5.0)
    assert t.selected == 1 and heard == ["s1"]
    app.click(120.0, 10.0)
    assert t.order == [2, 0, 3, 1] and t.selected == 1  # (by number, and it stays chosen)
    app.click(120.0, 10.0)
    assert t.order == [1, 3, 0, 2] and t.descending
    # The edge of a column, and a column to another place.
    app.pointer("down", 101.0, 10.0)
    app.pointer("move", 131.0, 10.0)
    app.pointer("up", 131.0, 10.0)
    app.frame()
    assert name.width == 130.0
    app.pointer("down", 20.0, 10.0)
    app.pointer("move", 180.0, 10.0)
    app.pointer("up", 180.0, 10.0)
    app.frame()
    assert t.columns[0] is size and t.columns[1] is name and t.sort_column is size
    t.show_column(note, False)
    app.frame()
    assert len(t.places()) == 2
    # A cell is changed.
    heard.clear()
    t.edit(3, name)
    app.frame()
    app.type("Cherry")
    app.key("enter")
    assert names[3] == "Cherry" and heard == ["3=Cherry"] and t.editor is None
    t.edit(3, name)
    app.type("no")
    app.key("escape")
    assert names[3] == "Cherry" and t.editor is None
    t.sort_by(None)
    assert t.order == [0, 1, 2, 3]
    # The field stays with its row, and is given up when that may be gone.
    heard.clear()
    t.edit(3, name)
    app.type("Date")
    field = t.editor
    assert field is not None and field.y == 3.0 * t.row_height
    t.sort_by(size, True)
    app.frame()
    assert t.order == [1, 3, 0, 2] and t.editor is field and field.y == t.row_height
    app.key("enter")
    assert heard == ["3=Date"]
    t.sort_by(None)
    t.edit(3, name)
    app.type("no")
    t.refresh(2)
    app.frame()
    assert t.editor is None and names[3] == "Date"
    assert t.order == [0, 1] and t.selection == {1}
    app.end()


def test_plot() -> None:
    assert tick_step(10.0, 5.0) == 2.0 and near(tick_step(0.7, 6.0), 0.2)
    assert tick_text(0.30000000000000004, 0.1) == "0.3" and tick_text(20.0, 5.0) == "20"
    app = ui.TestApp(400.0, 300.0)
    p = ui.Plot()
    s = p.line([0.0, 10.0, 5.0], name="a")
    p.bars([1.0, float("nan"), 2.0], name="b")
    app.root.add(p.options(anchor="full"))
    app.frame()
    assert app.triangles() > 50
    x0, y0, x1, y1 = p.view
    assert x0 == -0.4 and x1 == 2.4 and y0 < 0.0 and y1 > 10.0
    x, y = p.to_view(1.0, 10.0)
    px, py = p.from_view(x, y)
    assert near(px, 1.0) and near(py, 10.0, 0.01)
    app.pointer("wheel", x, y, wheel=2.0)
    assert not p.fits and p.view[2] - p.view[0] < 2.8
    nx, ny = p.to_view(1.0, 10.0)
    assert near(nx, x, 0.1) and near(ny, y, 0.1)
    app.frame(1.0)
    app.click(200.0, 150.0)
    app.click(200.0, 150.0)
    app.frame()
    assert p.fits
    app.click(385.0, 20.0)
    assert not s.visible
    many = ui.Plot(axes=False)
    many.line([math.sin(float(i)) for i in range(20000)])
    app.root.clear()
    app.root.add(many.options(width=100.0, height=30.0))
    app.frame()
    assert app.triangles() < 20000  # (a few points for each column of pixels)
    # Numbers so big that a step does not change them, and a view with no height.
    now = 1.7e18
    big = ui.Plot()
    big.line([now, now], [now, now + 1000.0])
    big.low = 3.0
    big.high = 3.0
    app.root.clear()
    app.root.add(big.options(anchor="full"))
    app.frame()
    assert big.view[2] > big.view[0] and big.view[3] > big.view[1]
    big.low = big.high = None
    app.frame()
    assert big.view[3] > big.view[1]
    assert ticks(0.0, 10.0, 5.0) == [0.0, 5.0, 10.0] and len(ticks(1.0, 2.0, 5.0)) == 0
    assert ticks(-7.0, 4.0, 5.0) == [-5.0, 0.0] and len(ticks(now, now + 512.0, 0.5)) <= 1026
    # What is far outside is cut where the line leaves, not bent.
    assert cut_line(0.0, 0.0, 400.0, 200.0, 100.0) == (0.0, 0.0, 100.0, 50.0)
    assert cut_line(-300.0, 0.0, 300.0, 0.0, 100.0) == (-100.0, 0.0, 100.0, 0.0)
    assert cut_line(0.0, 300.0, 300.0, 0.0, 100.0) is None
    h = many.histogram([1.0, 1.0, 2.0, 5.0], 4)
    assert h.ys == [2.0, 1.0, 0.0, 1.0]
    app.end()


def test_combo() -> None:
    app = ui.TestApp(400.0, 400.0)
    heard: list[int] = []
    c = ui.ComboBox(["Apple", "Banana", "Cherry"], 0, lambda i: heard.append(i), free=True)
    app.root.add(c.options(width=200.0))
    app.click_on(c)
    app.type("AN")
    app.key("enter")
    assert c.value == "Banana" and heard == [1] and c.focused
    app.key("enter")
    app.type("Durian")
    app.key("enter")
    assert c.value == "Durian" and c.selected == -1 and heard == [1, -1]
    app.click_on(c)
    app.key("down")
    app.key("enter")
    assert c.value == "Banana"
    app.click_on(c)
    app.click(50.0, c.height + 55.0)
    assert c.value == "Apple"
    # A choice replaces what was typed.
    c.type_in("Durian")
    assert c.value == "Durian"
    app.key("down")
    assert c.value == "Apple" and c.selected == 0
    c.type_in("Durian")
    c.selected = 2
    assert c.value == "Cherry"
    app.end()


def test_dates() -> None:
    assert days_of(2024, 2) == 29 and days_of(1900, 2) == 28 and days_of(2026, 4) == 30
    assert weekday_of(2026, 12, 24) == 3 and weekday_of(2000, 1, 1) == 5
    app = ui.TestApp(400.0, 400.0)
    heard: list[tuple[int, int, int]] = []
    f = ui.DateField((2026, 12, 31), lambda d: heard.append(d))
    app.root.add(f.options(width=150.0))
    app.frame()
    assert f.text == "2026-12-31"
    app.click_on(f)
    app.key("right")
    app.key("page_down")
    app.key("enter")
    assert heard == [(2027, 2, 1)] and f.focused
    days = ui.Calendar((2027, 1, 31))
    app.root.clear()
    app.root.add(days)
    app.frame()
    days.step_months(1)
    assert days.date == (2027, 2, 28)
    x, y, w, h = days.content_rect
    app.click(x + 10.0, y + 2.0 * 28.0 + 10.0)  # February 2027 begins on a Monday
    assert days.date == (2027, 2, 1)
    app.end()


def test_menu_button() -> None:
    app = ui.TestApp(400.0, 400.0)
    heard: list[str] = []
    b = ui.MenuButton(
        "Menu",
        [
            ui.MenuItem("One", lambda: heard.append("1")),
            ui.MenuItem("Two", lambda: heard.append("2")),
        ],
    )
    app.root.add(b)
    app.click_on(b)
    app.key("down")
    app.key("enter")
    assert len(heard) == 1
    app.end()


def test_looks() -> None:
    app = ui.TestApp(400.0, 300.0)
    tabs = ui.Tabs()
    tabs.add_page(ui.TabPage("A", ui.VBox().add(ui.Button("b"), ui.ProgressBar(0.5, "half"))))
    tabs.add_page(ui.TabPage("B"))
    app.root.add(tabs.options(anchor="full"))
    heights: list[float] = []
    for look in ("tide", "slate", "coral"):
        for light in (False, True):
            ui.set_theme(ui.default_theme(light, look))
            app.frame()
            assert app.triangles() > 50
        page = tabs.pages[0].children[0].children[0]
        heights.append(page.height)
    assert heights[1] < heights[0] < heights[2]
    failed = False
    try:
        ui.default_theme(look="other")
    except ValueError:
        failed = True
    assert failed
    app.end()


class Said:
    """What the calls below gave back."""

    def __init__(self) -> None:
        self.number = 1.0
        self.low = 0.2
        self.high = 0.8
        self.vector = [1.0, 2.0]
        self.angle = 0.0
        self.choice = 0
        self.line = -1
        self.row = -1
        self.on = False
        self.menu = -1
        self.links = 0
        self.show_tab = True
        self.inside = False
        self.text = ""
        self.off = True
        self.offs = 0


def show_all(im: ui.Immediate, a: Said) -> None:
    with im.column():
        a.number = im.drag("Number", a.number, 1.0, suffix=" m")
        a.low, a.high = im.range_slider("Range", a.low, a.high)
        a.vector = im.vector("Vector", a.vector, 1.0)
        a.angle = im.angle("Angle", a.angle)
        a.choice = im.dropdown("Choice", a.choice, ["a", "b", "c"])
        a.choice = im.combo("Search", a.choice, ["a", "b", "c"])
        a.line = im.list_box("Lines", a.line, ["one", "two", "three"], rows=3)
        a.row = im.table("Rows", ["A", "B"], [["1", "2"], ["3", "4"]], a.row, rows=2)
        a.on = im.selectable("Selectable", a.on)
        with im.row():
            if im.link("link"):
                a.links += 1
            if im.arrow_button("left"):
                a.links += 10
            m = im.menu("Menu", ["x", "y"])
            if m >= 0:
                a.menu = m
            im.spinner()
            im.tooltip("It works")
        im.plot("sine", [0.0, 1.0, 0.5])
        im.color("Colour", 0xFF0000FF)
        im.date("Date", (2026, 12, 24))
        a.text = im.text_input("Text", a.text, rows=3)
        im.progress(busy=True)
        im.separator("Title")
        im.bullet("dot")
        with im.disabled(a.off):
            if im.button("Off"):
                a.offs += 1
        with im.collapsing("Fold") as fold:
            a.inside = fold.is_open
            im.label("inside")
        with im.tabs():
            with im.tab("First"):
                im.label("1")
            if a.show_tab:
                with im.tab("Second") as second:
                    im.label(f"2 {second.is_open}")
        with im.grid(2):
            im.label("g1")
            im.label("g2")
        with im.scroll(40.0):
            for i in range(10):
                im.label(f"line {i}", id=f"{i}")
    with im.window("Window", 250.0, 10.0, width=120.0, height=80.0):
        im.label("in it")


def under(c: ui.Control, wanted: Callable[[ui.Control], bool]) -> list[ui.Control]:
    found: list[ui.Control] = []
    for k in c.children:
        if wanted(k):
            found.append(k)
        found.extend(under(k, wanted))
    return found


def test_immediate() -> None:
    app = ui.TestApp(400.0, 1400.0)
    a = Said()
    im = ui.Immediate(app.root, lambda i: show_all(i, a))
    app.frame()
    app.frame()
    n = len(app.root.children)
    x, y, w, h = under(app.root, lambda c: isinstance(c, ui.DragNumber))[0].window_rect
    app.pointer("down", x + 10.0, y + 5.0)
    app.pointer("move", x + 20.0, y + 5.0)
    app.frame()
    app.pointer("up", x + 20.0, y + 5.0)
    app.frame()
    assert a.number == 11.0
    x, y, w, h = under(app.root, lambda c: isinstance(c, ui.RangeSlider))[0].window_rect
    app.click(x + 1.0, y + h * 0.5)
    app.frame()
    assert a.low == 0.0 and a.high == 0.8
    x, y, w, h = under(app.root, lambda c: isinstance(c, ui.ListView))[0].window_rect
    app.click(x + 20.0, y + 4.0 + 24.0 + 10.0)
    app.frame()
    assert a.line == 1
    app.click_on(under(app.root, lambda c: isinstance(c, ui.Selectable))[0])
    app.click_on(under(app.root, lambda c: isinstance(c, ui.Link))[0])
    app.click_on(under(app.root, lambda c: isinstance(c, ui.ArrowButton))[0])
    app.frame()
    assert a.on and a.links == 11
    app.click_on(under(app.root, lambda c: isinstance(c, ui.MenuButton))[0])
    app.key("down")
    app.key("down")
    app.key("enter")
    app.frame()
    assert a.menu == 1
    off = under(app.root, lambda c: isinstance(c, ui.Button) and c.text == "Off")
    app.click_on(off[0])
    app.frame()
    assert a.offs == 0
    a.off = False
    app.frame()
    app.click_on(off[0])
    app.frame()
    assert a.offs == 1
    fold = under(app.root, lambda c: isinstance(c, ui.Collapsing))[0]
    app.click_on(fold.children[0])
    app.frame()
    assert a.inside
    tabs = under(app.root, lambda c: isinstance(c, ui.Tabs))[0]
    x, y, w, h = tabs.window_rect
    app.click(x + 70.0, y + 10.0)
    app.frame()
    app.frame()
    texts = [
        c.text for c in under(tabs, lambda c: isinstance(c, ui.Label)) if isinstance(c, ui.Label)
    ]
    assert texts == ["1", "2 True"], ", ".join(texts)
    a.show_tab = False
    app.frame()
    app.frame()
    assert len(under(tabs, lambda c: isinstance(c, ui.TabPage))) == 1
    assert len(app.root.children) == n
    im.stop()
    app.frame()
    assert len(app.root.children) == 0
    app.end()


def main() -> None:
    test_drag_number()
    test_vectors()
    test_sliders()
    test_small_ones()
    test_collapsing()
    test_inner_window()
    test_inner_window_stays_inside()
    test_zoom_view()
    test_table()
    test_plot()
    test_combo()
    test_dates()
    test_menu_button()
    test_immediate()
    test_looks()
    print("more: ok")


if __name__ == "__main__":
    main()
