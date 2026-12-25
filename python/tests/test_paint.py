"""Bitmaps, the canvas, colours and immediate mode, without a window."""

import finlet as ui


def png() -> bytes:
    """A file: two pixels, red and green."""
    return (
        b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x02\x00\x00\x00\x01\x08\x06\x00\x00\x00"
        b"\xf4\x22\x7f\x8a\x00\x00\x00\x0eIDATx\xdac\xf8\xcf\xc0\xf0\x1f\x04\x01\x10\xf8\x03\xfdS\xfd"
        b"\x8f\x19\x00\x00\x00\x00IEND\xaeB`\x82"
    )


def test_bitmap() -> None:
    app = ui.TestApp()
    b = ui.Bitmap(32, 16)
    assert b.width == 32 and b.height == 16 and b.pixel(0, 0) == 0
    b.fill(0xFF0000FF, 0, 0, 16, 16)
    assert b.pixel(3, 3) == 0xFF0000FF and b.pixel(20, 3) == 0
    kept = b.read(0, 0, 4, 4)
    assert len(kept) == 64 and kept[0] == 255 and kept[1] == 0
    b.flood(20, 3, 0x0000FFFF)
    assert b.pixel(31, 15) == 0x0000FFFF
    b.write(20, 4, 4, 4, kept)
    assert b.pixel(21, 5) == 0xFF0000FF
    c = b.copy()
    b.fill(0)
    assert b.pixel(21, 5) == 0 and c.pixel(21, 5) == 0xFF0000FF
    s = ui.Stroke(b, ui.Brush(0x00FF00FF, 6.0, hardness=1.0), 5.0, 8.0)
    s.to(25.0, 8.0)
    assert b.pixel(15, 8) == 0x00FF00FF and b.pixel(15, 1) == 0
    x, y, w, h = s.changed
    assert x <= 2 and x + w >= 28 and y <= 5 and y + h >= 11
    thin = ui.Bitmap(32, 16)
    t = ui.Stroke(thin, ui.Brush(0x000000FF, 10.0, hardness=1.0), 4.0, 8.0, 0.0)
    t.to(28.0, 8.0, 1.0)
    assert thin.pixel(5, 11) == 0 and thin.pixel(27, 11) != 0
    app.end()


def test_clipboard() -> None:
    app = ui.TestApp()
    heard: list[str] = []

    def came(b: ui.Bitmap | None) -> None:
        heard.append("none" if b is None else f"{b.width}x{b.height} {b.pixel(1, 0):08x}")

    ui.paste_bitmap(came)
    assert len(heard) == 0
    app.frame()
    b = ui.Bitmap(3, 2)
    b.fill(0xFF000080)
    assert ui.copy_bitmap(b)
    ui.paste_bitmap(came)
    app.frame()
    app.frame()
    assert heard == ["none", "3x2 ff000080"], ", ".join(heard)
    app.end()


def test_files_as_bytes() -> None:
    """What the program read itself."""
    app = ui.TestApp()
    file = png()
    b = ui.decode_bitmap(file)
    assert b.width == 2 and b.height == 1
    assert b.pixel(0, 0) == 0xFF0000FF and b.pixel(1, 0) == 0x00FF00FF
    for wrong in (b"", b"no picture", file[:40]):
        try:
            ui.decode_bitmap(wrong)
            raise AssertionError("a picture")
        except ValueError:
            pass
        try:
            ui.decode_font(wrong, "wrong")
            raise AssertionError("a font")
        except ValueError:
            pass
    app.end()


def test_curves() -> None:
    app = ui.TestApp()
    ink = ui.Brush(0x000000FF, 4.0, hardness=1.0)
    corner = ui.Bitmap(100, 100)
    s = ui.Stroke(corner, ink, 10.0, 10.0)
    s.to(90.0, 10.0)
    s.to(90.0, 90.0)
    s.end()
    assert corner.pixel(88, 11) != 0
    round = ui.Bitmap(100, 100)
    s = ui.Stroke(round, ink, 10.0, 10.0, smooth=True)
    assert round.pixel(10, 10) != 0
    s.to(90.0, 10.0)
    assert round.pixel(48, 10) != 0 and round.pixel(60, 10) == 0  # half a step behind
    s.to(90.0, 90.0)
    assert round.pixel(88, 11) == 0 and round.pixel(79, 20) != 0 and round.pixel(90, 80) == 0
    s.end()
    assert round.pixel(90, 88) != 0
    x, y, w, h = s.changed
    assert x <= 8 and y <= 8 and x + w >= 92 and y + h >= 92
    c = Curves()
    app.root.add(c.options(anchor="full"))
    app.frame()
    assert app.triangles() > 40
    app.end()


class Curves(ui.Control):
    def draw(self, p: ui.Painter) -> None:
        p.curve((10.0, 10.0), (110.0, 10.0), (10.0, 110.0), (110.0, 110.0), 2.0, 0xFFFFFFFF)
        p.smooth([(10.0, 10.0), (60.0, 90.0), (110.0, 10.0)], 2.0, 0xFFFFFFFF, True)


def test_canvas() -> None:
    app = ui.TestApp(232.0, 132.0)
    canvas = ui.Canvas(100, 50)
    layer = canvas.add_layer(name="ink")
    points: list[ui.PenPoint] = []
    canvas.on_begin = lambda p: points.append(p)
    canvas.on_move = lambda p: points.append(p)
    canvas.on_end = lambda p: points.append(p)
    app.root.add(canvas.options(anchor="full"))
    app.frame()
    assert canvas.zoom == 2.0 and canvas.view_x == 16.0 and canvas.view_y == 16.0
    app.pointer("move", 16.0, 16.0, kind=2, pressure=0.0)
    app.pointer("down", 16.0, 16.0, kind=2, pressure=0.25)
    for i in range(5):  # all between two frames
        app.pointer("move", 26.0 + float(i) * 10.0, 16.0, kind=2, pressure=0.5)
    app.pointer("up", 66.0, 16.0, kind=2, pressure=0.0)
    app.frame()
    assert len(points) == 7 and points[0].x == 0.0 and points[0].pressure == 0.25
    assert (
        points[1].x == 5.0
        and points[5].x == 25.0
        and points[5].pressure == 0.5
        and points[5].device == "pen"
    )
    canvas.zoom_at(4.0, 16.0, 16.0)
    assert canvas.to_picture(16.0, 16.0) == (0.0, 0.0) and canvas.to_picture(20.0, 16.0) == (
        1.0,
        0.0,
    )
    app.pointer("move", 50.0, 50.0)
    app.pointer("down", 50.0, 50.0, button=3)
    app.pointer("move", 60.0, 55.0)
    app.pointer("up", 60.0, 55.0, button=3)
    assert canvas.view_x == 26.0 and canvas.view_y == 21.0 and len(points) == 7
    layer.bitmap.fill(0xFF0000FF)
    layer.opacity = 0.5
    flat = canvas.flatten(0xFFFFFFFF)
    c = flat.pixel(5, 5)
    assert c >> 24 == 255 and 120 <= (c >> 16 & 255) <= 135
    app.end()


def test_canvas_tells_its_view() -> None:
    app = ui.TestApp(232.0, 132.0)
    canvas = ui.Canvas(100, 50)
    old = ui.Label("old")
    column = ui.VBox().options(anchor="full").add(canvas.options(grow=1.0), old)
    seen: list[float] = []

    def viewed() -> None:
        seen.append(canvas.zoom)
        if old.alive:
            old.destroy()

    canvas.on_view = viewed
    app.root.add(column)
    app.frame()
    app.frame()
    app.frame()
    assert len(seen) == 1 and seen[0] == canvas.zoom and not old.alive
    app.end()


def test_colors() -> None:
    app = ui.TestApp()
    assert (
        ui.from_hsv(0.0, 1.0, 1.0) == 0xFF0000FF and ui.from_hsv(1.0 / 3.0, 1.0, 1.0) == 0x00FF00FF
    )
    h, s, v = ui.to_hsv(0x336699FF)
    assert ui.from_hsv(h, s, v) == 0x336699FF
    assert ui.hex_text(0x336699FF) == "#336699" and ui.read_hex("#fff") == 0xFFFFFFFF
    assert ui.read_hex("red") is None
    heard: list[int] = []
    picker = ui.ColorPicker(0xFF0000FF, lambda c: heard.append(c))
    app.root.add(picker.options(width=226.0))
    app.frame()
    area = picker.area
    app.click(100.0, area.height - 0.1)
    assert heard[-1] == 0x000000FF
    picker.hex.grab_focus()
    picker.hex.select_all()
    app.type("#0000ff")
    assert picker.color == 0x0000FFFF and abs(area.hue - 2.0 / 3.0) < 0.001
    field = ui.ColorField(0x00FF00FF, lambda c: heard.append(c))
    app.root.add(field.options(x=300.0, y=0.0))
    app.click_on(field)
    assert field.window == 0
    app.key("escape")
    app.end()


class Settings:
    def __init__(self) -> None:
        self.size = 1.0
        self.on = False
        self.mode = "a"
        self.name = "x"
        self.pressed = 0
        self.more = True


def test_immediate() -> None:
    app = ui.TestApp()
    st = Settings()

    def show(im: ui.Immediate) -> None:
        with im.panel("Tools", 0.0, 0.0, width=300.0):
            if im.button("Go"):
                st.pressed += 1
            if im.button("Go"):
                st.pressed += 10
            st.size = im.slider("Size", st.size, 0.0, 10.0)
            st.on = im.checkbox("On", st.on)
            with im.row():
                st.mode = im.radio("A", "a", st.mode)
                st.mode = im.radio("B", "b", st.mode)
            st.name = im.text_input("Name", st.name)
            if st.more:
                im.label(f"size {st.size:.0f}")

    im = ui.Immediate(app.root, show)
    app.frame()
    panel = app.root.children[0]
    column = panel.children[0]
    n = len(column.children)
    assert n == 8
    second = column.children[2]
    app.click_on(second)
    app.frame()
    assert st.pressed == 10
    app.click_on(column.children[4])
    app.frame()
    assert st.on
    app.click_on(column.children[5].children[1])
    app.frame()
    assert st.mode == "b"
    st.size = 7.0
    st.more = False
    app.frame()
    slider = column.children[3].children[1]
    assert isinstance(slider, ui.Slider) and slider.value == 7.0
    assert len(column.children) == n - 1 and column.children[2] is second
    app.click_on(column.children[6].children[1])
    app.key("end")
    app.type("y")
    app.frame()
    assert st.name == "xy"
    im.stop()
    assert len(app.root.children) == 0
    app.end()


def main() -> None:
    test_canvas_tells_its_view()
    test_bitmap()
    test_clipboard()
    test_files_as_bytes()
    test_curves()
    test_canvas()
    test_colors()
    test_immediate()
    print("paint: ok")


if __name__ == "__main__":
    main()
