"""A UI as JSON, and back."""

import finlet as ui


def png() -> bytes:
    """A file: two pixels, red and green."""
    return (
        b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x02\x00\x00\x00\x01\x08\x06\x00\x00\x00"
        b"\xf4\x22\x7f\x8a\x00\x00\x00\x0eIDATx\xdac\xf8\xcf\xc0\xf0\x1f\x04\x01\x10\xf8\x03\xfdS\xfd"
        b"\x8f\x19\x00\x00\x00\x00IEND\xaeB`\x82"
    )


class Card(ui.Panel):
    """A widget of a program's own."""

    def __init__(self, title: str) -> None:
        super().__init__()
        self.title = title


def make_card(f: ui.Fields) -> ui.Control:
    return Card(f.text("title")).add(*f.controls())


def save_card(c: ui.Control, f: ui.Fields) -> None:
    if isinstance(c, Card):
        f.put("title", c.title)
        f.put_controls(c.children)


def small() -> ui.Control:
    return ui.VBox(gap=8.0).add(
        ui.Label("Name"),
        ui.TextInput(placeholder="Yours").options(name="name", grow=1.0),
        ui.Button("OK", classes="primary").options(name="ok", tooltip="Saves it"),
    )


SMALL = """{
  "format": "finlet.ui",
  "version": 1,
  "root": {
    "type": "VBox",
    "gap": 8,
    "children": [
      {
        "type": "Label",
        "text": "Name"
      },
      {
        "type": "TextInput",
        "name": "name",
        "placeholder": "Yours",
        "grow": 1
      },
      {
        "type": "Button",
        "name": "ok",
        "text": "OK",
        "classes": "primary",
        "tooltip": "Saves it"
      }
    ]
  }
}
"""


def test_small() -> None:
    app = ui.TestApp(400.0, 300.0)
    assert ui.to_json(small()) == SMALL
    form = ui.from_json(SMALL)
    assert ui.to_json(form.root) == SMALL
    heard: list[str] = []
    name = form.text_input("name")
    form.button("ok").on_press = lambda: heard.append(name.text)
    app.root.add(form.root.options(anchor="full"))
    app.click_on(name)
    app.type("Aoi")
    app.click_on(form.button("ok"))
    assert heard == ["Aoi"]
    assert '"text": "Aoi"' in ui.to_json(form.root)  # (as it is now)
    app.end()


def values() -> ui.Control:
    group = ui.RadioGroup("b")
    other = ui.RadioGroup()
    secret = ui.TextInput("secret", password=True)
    combo = ui.ComboBox(["x", "y"], free=True, rows=4)
    combo.type_in("mine")
    mixed = ui.Checkbox("Some")
    mixed.mixed = True
    pressed = ui.Button("Down")
    pressed.checked = True
    return ui.VBox(gap=2.0, align="start", justify="center", wrap=False).add(
        ui.Label("a\n「b」", align="right", valign="top", wrap=True, overflow="clip"),
        ui.Bullet("dot"),
        pressed,
        ui.Link("Site", url="https://example.com"),
        ui.Selectable("Pick", True),
        ui.ArrowButton("up"),
        ui.MenuButton("Do", [ui.MenuItem("This"), ui.separator(), ui.MenuItem("That")]),
        ui.Checkbox("On", True),
        mixed,
        ui.Toggle("Lamp", True),
        ui.RadioButton("A", group, "a"),
        ui.RadioButton("B", group, "b"),
        ui.RadioButton("C", other),
        ui.Slider(3.0, 1.0, 9.0, 0.5, vertical=True),
        ui.RangeSlider(2.0, 4.0, 1.0, 5.0),
        ui.ProgressBar(0.4, "40 %"),
        ui.ProgressBar(busy=True),
        ui.Spinner(),
        ui.Separator(text="More"),
        ui.TextInput("one\ntwo", multiline=True, max_length=40).options(min_width=80.0),
        secret,
        ui.NumberField(1.25, 0.0, 9.0, 0.25, 2),
        ui.SpinBox(5.0, 0.0, 10.0),
        ui.DragNumber(0.5, 0.0, 1.0, 0.01, 2, prefix="X", suffix="m"),
        ui.AngleField(0.5),
        ui.VectorField([1.0, 2.0, 3.0]),
        ui.Dropdown(["Red", "Green"], 1),
        combo,
        ui.Calendar((2026, 12, 25), sunday_first=True),
        ui.DateField((2026, 12, 25)),
        ui.ColorPicker(0x336699FF, alpha=False),
        ui.ColorField(0x33669980),
        ui.ColorSwatch(0xFF0000FF),
    )


def places() -> ui.Control:
    menu = ui.MenuBar()
    menu.add_menu(
        "File",
        [
            ui.MenuItem("Open", shortcut="ctrl+o"),
            ui.separator(),
            ui.MenuItem("Recent", items=[ui.MenuItem("One", checked=True)]),
            ui.MenuItem("Quit", enabled=False),
        ],
    )
    tabs = ui.Tabs()
    tabs.add_page(ui.TabPage("First", ui.Label("1")))
    tabs.add_page(ui.TabPage("Second", ui.Label("2")))
    tabs.selected = 1
    split = ui.Split("column")
    split.add_pane(ui.ListView(["a", "b", "c"], multiple=True, row_height=20.0), 2.0)
    tree = [ui.TreeNode("Scene", [ui.TreeNode("Camera"), ui.TreeNode("Light")], open=True)]
    split.add_pane(ui.TreeView(tree), 0.0, 60.0)
    floor = ui.Panel().options(min_height=150.0)
    folded = ui.InnerWindow("Folded", ui.Label("in"), x=4.0, y=90.0, width=90.0, height=70.0)
    folded.fold(True)
    floor.add(
        ui.InnerWindow("Tool", ui.Label("in"), x=8.0, y=6.0, resizable=False, collapsible=False),
        folded,
        ui.Control(200.0, 10.0, 20.0, 30.0).options(anchor="top_right"),
    )
    floor.children[2].set_offset(1.0, 2.0, 3.0, 4.0)
    docks = ui.DockSpace(ui.Label("middle"))
    left = docks.dock(ui.DockPanel("Left", ui.Label("l"), key="left", closable=True), "left")
    docks.tab(ui.DockPanel("Beside", ui.Label("b")), left)
    docks.dock(ui.DockPanel("Below", ui.Label("d")), "bottom")
    grid = ui.Grid(3, gap=3.0).add(ui.Label("1"), ui.Label("2"), ui.Label("3"), ui.Label("4"))
    zoom = ui.ZoomView(ui.Label("big"), zoom=2.0)
    zoom.move_view(5.0, 6.0)
    styled = ui.Panel().set_number("radius", 3.0).set_color("background", 0x11223344)
    styled.set_padding(1.0, 2.0, 3.0, 4.0)
    styled.options(
        margin=5.0, visible=False, opacity=0.5, z_index=3, cursor="move", align_self="end"
    )
    styled.set_anchor_box(0.1, 0.2, 0.8, 0.9)
    return ui.VBox(gap=0.0).add(
        menu,
        tabs.options(min_height=80.0),
        split.options(min_height=140.0, disabled=True),
        floor,
        docks.options(min_height=200.0),
        grid,
        zoom.options(min_height=40.0),
        styled,
        ui.HBox().add(ui.Spacer(), ui.Center().add(ui.Label("c")), ui.Separator(True)),
        ui.Flex("column", wrap=True),
        ui.Collapsing("More", ui.Label("inside"), is_open=True),
        ui.Scroll(ui.VBox().add(ui.Label("far")), horizontal=True, vertical=False),
        Card("mine").add(ui.Label("in the card")),
    )


def rects(c: ui.Control, out: list[tuple[float, float, float, float]]) -> None:
    out.append(c.window_rect)
    for k in c.children:
        rects(k, out)


def test_there_and_back() -> None:
    """The second text is the first, and what is made from it is laid out the same."""
    ui.register("Card", make_card, save_card)
    for part in (0, 1):
        app = ui.TestApp(600.0, 1400.0)
        made = values() if part == 0 else places()
        app.root.add(made.options(anchor="full"))
        app.frame()
        text = ui.to_json(made)
        first: list[tuple[float, float, float, float]] = []
        rects(made, first)
        assert "secret" not in text
        made.destroy()
        form = ui.from_json(text)
        app.root.add(form.root)
        app.frame()
        again = ui.to_json(form.root)
        if again != text:
            a = text.split("\n")
            b = again.split("\n")
            for i in range(min(len(a), len(b))):
                if a[i] != b[i]:
                    print(i, a[i - 1], a[i], "|", b[i])
                    break
        assert again == text
        second: list[tuple[float, float, float, float]] = []
        rects(form.root, second)
        for i in range(min(len(first), len(second))):
            if first[i] != second[i]:
                print(part, i, first[i], second[i])
        assert first == second and len(first) > 30
        if part == 1:
            assert form.item("File/Recent/One").checked and not form.item("File/Quit").enabled
            assert "group" not in text
        app.end()


def test_pictures() -> None:
    """By the program's ID, as base64, and by a URI."""
    app = ui.TestApp()
    hero = ui.Bitmap(4, 2)
    hero.fill(0x336699FF)
    hero.resource = "hero"
    own = ui.Bitmap(3, 3, smooth=False)
    own.fill(0xFF0000FF, 1, 1, 1, 1)
    file = own.to_base64()
    far = ui.bitmap_from_base64(file)
    far.uri = "https://example.com/a.png"
    canvas = ui.Canvas(3, 3)
    canvas.add_layer(own, "ink").opacity = 0.5
    canvas.add_layer(name="blank")
    made = ui.VBox().add(
        ui.Picture(hero, "cover").options(name="hero"),
        ui.Picture(own).options(name="own"),
        ui.PictureButton(far, text="Far", size=20.0).options(name="far"),
        canvas.options(name="canvas"),
        ui.Picture().options(name="none"),
        ui.PictureButton(hero).options(name="again"),
    )
    text = ui.to_json(made)
    assert '"image": {\n          "id": "hero"\n        }' in text
    assert '"uri": "https://example.com/a.png"' in text and '"smooth": false' in text
    # Without the program, an ID stays one.
    try:
        ui.from_json(text)
        raise AssertionError("who reads https?")
    except ValueError as e:
        assert str(e).startswith("root.children[2].image.uri: only a file's path")
    asked: list[str] = []

    def find(name: str) -> ui.Bitmap | None:
        asked.append(name)
        return hero if name == "hero" else None

    here = text.replace("https://example.com/a.png", "no/such.png")
    try:
        ui.from_json(here, folder="nowhere", find_image=find)
        raise AssertionError("a file")
    except ValueError as e:
        assert "nowhere/no/such.png" in str(e)
    embedded = ui.to_json(made, embed=True)
    assert '"uri"' not in embedded and '"id"' not in embedded
    form = ui.from_json(embedded)
    assert ui.to_json(form.root) == embedded and len(form.bitmaps) == 6
    p = form.control("hero")
    assert isinstance(p, ui.Picture)
    b = p.bitmap
    assert b is not None and b.width == 4 and b.pixel(3, 1) == 0x336699FF
    lone = '{"type": "Picture", "image": {"id": "hero"}}'
    file_of = '{"format": "finlet.ui", "version": 1, "root": '
    waiting = ui.from_json(file_of + lone + "}")
    assert '"id": "hero"' in ui.to_json(waiting.root)
    asked.clear()
    pair = '{"type": "VBox", "children": [' + lone + ", " + lone + "]}}"
    ui.from_json(file_of + pair, find_image=find)
    assert asked == ["hero"]
    try:
        ui.from_json((file_of + lone + "}").replace("hero", "gone"), find_image=find)
        raise AssertionError("no such")
    except ValueError as e:
        assert str(e) == "root.image.id: the program has no picture 'gone'"
    assert wrong('{"type": "Picture", "image": "a.png"}').startswith("root.image: an object")
    assert wrong('{"type": "Picture", "image": {}}').startswith("root.image: one of")
    assert wrong('{"type": "Picture", "image": {"id": "a", "uri": "b"}}').startswith(
        "root.image: one"
    )
    assert wrong('{"type": "Picture", "image": {"base64": "?"}}') == (
        "root.image.base64: this is no base64"
    )
    # Painted on, it is no longer the file.
    far.fill(0)
    assert far.uri == ""
    app.end()


def test_read_uri() -> None:
    """The program's own loader gives the bytes."""
    app = ui.TestApp()
    asked: list[str] = []

    def read(uri: str) -> bytes:
        asked.append(uri)
        return png()

    text = '{"format": "finlet.ui", "version": 1, "root": '
    text += '{"type": "Picture", "image": {"uri": "pack://a.png"}}}'
    form = ui.from_json(text, read_uri=read)
    assert asked == ["pack://a.png"] and form.bitmaps[0].width == 2
    assert '"uri": "pack://a.png"' in ui.to_json(form.root)
    app.end()


def test_gradients_and_shadows() -> None:
    app = ui.TestApp()
    card = ui.Panel()
    card.set_gradient([0x4060FFFF, 0x20308FFF], end=(1.0, 0.0), at=[0.25, 1.0])
    card.set_shadow(0x00000060, 12.0, y=4.0)
    app.root.add(card)
    app.frame()
    text = ui.to_json(card)
    assert '"at": [' in text and '"blur": 12' in text
    again = ui.from_json(text).root
    assert ui.to_json(again) == text
    card.set_color("background", 0xFF0000FF)  # in place of the gradient
    card.set_shadow(0)
    text = ui.to_json(card)
    assert "gradient" not in text and '"shadow": null' in text
    assert ui.to_json(ui.from_json(text).root) == text
    card.clear_style("shadow")
    assert "shadow" not in ui.to_json(card)
    failed = False
    try:
        card.set_shadow(0x000000FF, -1.0)
    except ValueError:
        failed = True
    assert failed
    app.end()


def wrong(root: str) -> str:
    """What is said about it."""
    try:
        ui.from_json('{"format": "finlet.ui", "version": 1, "root": ' + root + "}")
    except ValueError as e:
        return str(e)
    return ""


def test_errors() -> None:
    app = ui.TestApp()
    assert wrong('{"type": "VBox"}') == ""
    assert wrong('{"type": "Vbox"}').startswith("root.type: 'Vbox' is no widget")
    assert (
        wrong('{"type": "VBox", "children": [{"type": "Label"}, {"type": "Label", "text": 3}]}')
        == "root.children[1].text: a text is wanted"
    )
    assert wrong('{"type": "Label", "txet": ""}') == "root.txet: there is no such field here"
    assert wrong('{"type": "Label", "grow": true}') == "root.grow: a number is wanted"
    assert wrong('{"type": "Label", "opacity": "x"}') == "root.opacity: a number is wanted"
    assert wrong('{"type": "VBox", "align": "middle"}').startswith("root.align: 'middle' is none")
    assert wrong('{"type": "ColorField", "color": "#12"}').startswith("root.color: a colour")
    assert wrong('{"type": "Label", "style": {"text_color": "red"}}').startswith("root.style.text")
    bad = '{"type": "Label", "style": {"background": {"gradient": ["#000000"]}}}'
    assert wrong(bad) == "root.style.background: a gradient has 2 to 4 colours"
    assert wrong('{"type": "Tabs", "children": [{"type": "Label"}]}') == (
        "root.children: TabPages are wanted"
    )
    twice = '{"type": "VBox", "children": [{"type": "Label", "name": "a"}, {"type": "Label", "name": "a"}]}'
    assert wrong(twice) == "root.children[1].name: another control is named 'a'"
    for text in ("[]", '{"format": "finlet.theme"}', '{"format": "finlet.ui", "version": 2}'):
        try:
            ui.from_json(text)
            raise AssertionError(text)
        except ValueError:
            pass
    form = ui.from_json(SMALL)
    try:
        form.slider("ok")
        raise AssertionError("no slider")
    except TypeError as e:
        assert str(e) == "'ok' is no Slider, but a Button"
    # What needs the program leaves its place.
    table = ui.Table([ui.Column("A", lambda i: str(i))], 3).options(name="rows", grow=1.0)
    text = ui.to_json(ui.VBox().add(table))
    assert '"type": "Table",\n        "name": "rows"' in text
    try:
        ui.from_json(text)
        raise AssertionError("a table")
    except ValueError:
        pass
    ui.register("Table", lambda f: ui.Table([ui.Column("A", lambda i: str(i))], 3))
    assert ui.from_json(text).control("rows").parent is not None
    app.end()


def main() -> None:
    test_small()
    test_there_and_back()
    test_errors()
    test_pictures()
    test_read_uri()
    print("form: ok")


if __name__ == "__main__":
    main()
