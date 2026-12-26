"""Every widget of Finlet in one window.

snakehead run gallery.py          (in this folder; see ../../README.md)
"""

import math

import finlet as ui


class Tuning:
    def __init__(self) -> None:
        self.speed = 0.5
        self.lives = 3.0
        self.fast = True
        self.level = "easy"
        self.place = [0.0, 1.0, 2.0]
        self.color = 0xE07A5FFF


def values_page() -> ui.Control:
    status = ui.Label("Nothing was pressed.")
    bar = ui.ProgressBar(0.4)

    def say(text: str) -> None:
        status.text = text

    def slide(v: float) -> None:
        bar.value = v
        status.text = f"Slider: {v:.2f}"

    group = ui.RadioGroup("Two", lambda v: say(f"Radio: {v}"))
    left = ui.VBox(gap=10.0).add(
        ui.HBox(gap=8.0).add(
            ui.Button("Button", lambda: say("Button")).options(tooltip="A tooltip"),
            ui.Button("Primary", lambda: say("Primary"), classes="primary"),
            ui.Button("Disabled").options(disabled=True),
        ),
        ui.Checkbox("Checkbox", True, lambda on: say(f"Checkbox: {on}")),
        ui.Toggle("Toggle", False, lambda on: say(f"Toggle: {on}")),
        ui.HBox(gap=12.0).add(
            ui.RadioButton("One", group),
            ui.RadioButton("Two", group),
            ui.RadioButton("Three", group),
        ),
        ui.Slider(0.4, on_change=slide),
        bar,
        ui.Dropdown(["Red", "Green", "Blue"], 1, lambda i: say(f"Choice {i}")),
        status,
    )
    right = ui.VBox(gap=10.0).add(
        ui.TextInput("Text 日本語", placeholder="Type here"),
        ui.TextInput("", placeholder="Password", password=True),
        ui.TextInput(
            "Several lines:\nEnter makes a new one, and long ones are wrapped.", multiline=True
        ),
        ui.HBox(gap=8.0).add(
            ui.SpinBox(5.0, 0.0, 10.0).options(grow=1.0),
            ui.NumberField(1.25, 0.0, 10.0, 0.05, 2).options(grow=1.0),
            ui.ColorField(0x4D9DE0FF),
        ),
    )
    return ui.HBox(gap=24.0).add(
        left.options(grow=1.0, basis=0.0), right.options(grow=1.0, basis=0.0)
    )


def lists_page() -> ui.Control:
    names = [f"Row {i}" for i in range(10000)]
    rows = ui.ListView(names, multiple=True)
    rows.selected = 2

    def move(a: int, b: int) -> None:
        names.insert(b, names.pop(a))
        rows.selected = b
        rows.refresh()

    rows.on_move = move
    tree = ui.TreeView(
        [
            ui.TreeNode(
                "Scene",
                [
                    ui.TreeNode("Camera"),
                    ui.TreeNode("Player", [ui.TreeNode("Sprite"), ui.TreeNode("Shape")], open=True),
                ],
                open=True,
            ),
            ui.TreeNode("Assets", [ui.TreeNode("player.png")]),
        ]
    )
    said = [f"{i}: " + "a line that may go on " * (i % 4 + 1) for i in range(40)]
    log = ui.ListView(said, wrap=True, follow=True)

    def say() -> None:
        said.append(f"{len(said)}: one more")
        log.refresh(len(said) - 1)

    log.scroll_to_end()
    side = ui.VBox(gap=8.0).add(log.options(grow=1.0), ui.Button("Say something", say))
    return ui.Split("row", rows, tree, side)


def more_page() -> ui.Control:
    status = ui.Label("Nothing yet.")

    def say(text: str) -> None:
        status.text = text

    fruits = ["Apple", "Apricot", "Banana", "Cherry", "Grape", "Melon", "Orange", "Peach", "Pear"]
    mixed = ui.Checkbox("Some of them")
    mixed.mixed = True
    left = ui.VBox(gap=10.0).add(
        ui.Separator(text="Numbers"),
        ui.HBox(gap=8.0).add(
            ui.DragNumber(1.5, 0.0, 10.0, 0.05, 2, suffix=" m").options(grow=1.0),
            ui.AngleField(0.5).options(grow=1.0),
        ),
        ui.VectorField([1.0, 2.0, 3.0]),
        ui.RangeSlider(0.2, 0.7, on_change=lambda a, b: say(f"{a:.2f} to {b:.2f}")),
        ui.Slider(100.0, 1.0, 10000.0, 0.0, lambda v: say(f"{v:.0f}"), logarithmic=True),
        ui.HBox(gap=16.0).add(
            ui.Slider(0.6, vertical=True).options(min_height=70.0),
            ui.Slider(0.3, vertical=True).options(min_height=70.0),
            ui.VBox(gap=8.0)
            .options(grow=1.0)
            .add(ui.ProgressBar(0.6, "60 %"), ui.ProgressBar(busy=True), mixed),
        ),
        ui.Separator(text="Choices"),
        ui.HBox(gap=8.0).add(
            ui.ComboBox(fruits, 2, lambda i: say(f"Fruit {i}")).options(grow=1.0),
            ui.DateField((2027, 1, 15), lambda d: say(f"{d[0]}/{d[1]}/{d[2]}")).options(grow=1.0),
        ),
        ui.HBox(gap=8.0, align="center").add(
            ui.MenuButton("Menu", [ui.MenuItem("One"), ui.MenuItem("Two")]),
            ui.ArrowButton("left"),
            ui.ArrowButton("right"),
            ui.Spinner(),
            ui.Link("A link", lambda: say("Link")),
        ),
        ui.RichText(
            "Text with **bold**, *italic*, __underlined__, ~~old~~ and `code` parts, and [a link](Text).",
            say,
        ),
        status,
    )
    right = ui.VBox(gap=6.0).add(
        ui.Collapsing(
            "What is in here",
            ui.Bullet("A line"),
            ui.Bullet("Another"),
            ui.Checkbox("A box"),
            is_open=True,
        ),
        ui.Collapsing("And here", ui.Label("Nothing.")),
        ui.Selectable("Chosen", True),
        ui.Selectable("Not chosen"),
    )
    return ui.HBox(gap=24.0).add(
        left.options(grow=1.0, basis=0.0), right.options(grow=1.0, basis=0.0)
    )


def runner(ease: str) -> ui.Button:
    b = ui.Button(ease).options(min_width=90.0, align_self="start")

    def go() -> None:
        there = 0.0 if b.shift[0] > 100.0 else 300.0
        b.animate(shift=(there, 0.0), seconds=0.8, ease=ease)

    b.on_press = go
    return b


def card(text: str) -> ui.Panel:
    label = ui.Label(text).options(anchor="center").set_color("text_color", 0xFFFFFFFF)
    p = ui.Panel().options(width=150.0, height=90.0, min_width=150.0, min_height=90.0)
    p.set_number("radius", 12.0).set_number("border_width", 0.0)
    return p.add(label)


def looks_page() -> ui.Control:
    cards = ui.HBox(gap=28.0).add(
        card("Two colours")
        .set_gradient([0x5B8DEFFF, 0x7A4FE0FF])
        .set_shadow(0x00000070, 20.0, y=8.0),
        card("Across").set_gradient([0xFF8A5CFF, 0xE0468BFF], end=(1.0, 1.0)),
        card("Three")
        .set_gradient([0x23B5A4FF, 0x3F8FE0FF, 0x5B4FD0FF], end=(1.0, 0.0), at=[0.0, 0.3, 1.0])
        .set_shadow(0x3F8FE0A0, 24.0, y=0.0),
    )
    return ui.VBox().add(cards.options(margin=16.0))


def motion_page() -> ui.Control:
    page = ui.VBox(gap=10.0)
    for name in ("linear", "in_out", "out", "overshoot", "bounce", "spring"):
        page.add(runner(name))
    light = ui.Label("To and fro")
    light.animate(opacity=0.2, seconds=0.8, ease="in_out", times=0, back=True)
    return page.add(light)


def data_page() -> ui.Control:
    names = ["Player", "Camera", "Light", "Tree", "Rock", "House", "River", "Cloud"]
    sizes = [32.0, 0.0, 4.0, 128.0, 48.0, 512.0, 900.0, 300.0]

    def rename(row: int, text: str) -> None:
        names[row] = text

    table = ui.Table(
        [
            ui.Column("Name", lambda i: names[i], 120.0, on_edit=rename),
            ui.Column(
                "Size", lambda i: f"{sizes[i]:.0f}", 70.0, align="right", key=lambda i: sizes[i]
            ),
            ui.Column("Note", lambda i: f"Row number {i}", 120.0, grow=1.0),
        ],
        len(names),
    )
    table.selected = 3
    plot = ui.Plot()
    plot.line([math.sin(i * 0.1) for i in range(100)], name="sine")
    plot.line([math.cos(i * 0.1) * 0.6 for i in range(100)], name="cosine")
    plot.points(
        [math.sin(i * 0.5) * 0.8 for i in range(20)], [i * 5.0 for i in range(20)], name="samples"
    )
    bars = ui.Plot()
    bars.bars([3.0, 5.0, 2.0, 8.0, 6.0, 4.0], name="count")
    floor = ui.Panel().options(grow=1.0, basis=0.0)
    floor.clips = True  # (the windows' shadows)
    floor.add(
        ui.InnerWindow(
            "A window inside", ui.Label("Drag the title."), x=16.0, y=16.0, on_close=lambda: None
        ),
        ui.InnerWindow(
            "Another",
            ui.VBox(gap=8.0).add(ui.Checkbox("On", True), ui.Slider(0.5)),
            x=90.0,
            y=80.0,
            width=200.0,
        ),
    )
    return ui.VBox(gap=8.0).add(
        ui.HBox(gap=8.0)
        .options(grow=1.0, basis=0.0)
        .add(table.options(grow=1.0, basis=0.0), floor),
        ui.HBox(gap=8.0)
        .options(grow=1.0, basis=0.0)
        .add(plot.options(grow=2.0, basis=0.0), bars.options(grow=1.0, basis=0.0)),
    )


def colors_page() -> ui.Control:
    return ui.HBox(gap=16.0, align="start").add(ui.ColorPicker(0xE07A5FFF).options(min_width=260.0))


def main() -> None:
    app = ui.App("Finlet gallery", 860.0, 560.0)
    tuning = Tuning()
    light = ui.MenuItem("Light theme")
    looks = [ui.MenuItem("Tide", checked=True), ui.MenuItem("Slate"), ui.MenuItem("Coral")]

    def set_look() -> None:
        for look in looks:
            if look.checked:
                ui.set_theme(ui.default_theme(light.checked, look.text.lower()))

    def switch_theme() -> None:
        light.checked = not light.checked
        set_look()

    def choose_look(i: int) -> None:
        for k in range(len(looks)):
            looks[k].checked = k == i
        set_look()

    light.on_press = switch_theme
    looks[0].on_press = lambda: choose_look(0)
    looks[1].on_press = lambda: choose_look(1)
    looks[2].on_press = lambda: choose_look(2)

    def answer(i: int) -> None:
        if i == 1:
            app.quit()

    def ask() -> None:
        ui.message("Close the gallery?", "Quit", ["Cancel", "Quit"], answer)

    def second_window() -> None:
        w = app.open_window("Second window", 320.0, 160.0, x=80.0, y=80.0, parent=app.main)
        box = ui.VBox(gap=10.0).options(anchor="full", padding=16.0)
        w.root.add(box)
        box.add(
            ui.Label("Its own tree, input and focus."),
            ui.TextInput("text"),
            ui.Button("Close", w.close),
        )

    menu = ui.MenuBar()
    menu.add_menu(
        "File",
        [
            ui.MenuItem(
                "New window", second_window, shortcut="ctrl+n", enabled=app.can_open_windows
            ),
            ui.MenuItem("Toast", say_toast, shortcut="ctrl+t"),
            ui.separator(),
            ui.MenuItem("Quit", ask, shortcut="ctrl+q"),
        ],
    )
    more = ui.MenuItem("More", items=[ui.MenuItem("Of the same", enabled=False)])
    look_into = ui.MenuItem("Inspector", ui.toggle_inspector, shortcut="ctrl+shift+i")
    menu.add_menu("View", [light] + looks + [more, look_into])

    tabs = ui.Tabs()
    tabs.add_page(ui.TabPage("Values", values_page()))
    tabs.add_page(ui.TabPage("Lists", lists_page()))
    tabs.add_page(ui.TabPage("More", more_page()))
    tabs.add_page(ui.TabPage("Data", data_page()))
    tabs.add_page(ui.TabPage("Motion", motion_page()))
    tabs.add_page(ui.TabPage("Looks", looks_page()))
    tabs.add_page(ui.TabPage("Colours", colors_page()))
    now = ui.TabPage("Immediate")
    tabs.add_page(now)

    def tools(im: ui.Immediate) -> None:
        with im.panel("Written as calls", 12.0, 12.0, width=320.0):
            tuning.speed = im.slider("Speed", tuning.speed)
            tuning.lives = im.spinbox("Lives", tuning.lives, 0.0, 9.0)
            tuning.fast = im.checkbox("Fast", tuning.fast)
            with im.row():
                tuning.level = im.radio("Easy", "easy", tuning.level)
                tuning.level = im.radio("Hard", "hard", tuning.level)
            with im.collapsing("More of it") as more:
                if more.is_open:
                    tuning.place = im.vector("Place", tuning.place)
                    tuning.color = im.color("Colour", tuning.color)
                    im.plot("a line", [0.0, 3.0, 1.0, 4.0, 2.0])
            if im.button("Reset"):
                tuning.speed = 0.5
                tuning.lives = 3.0
            im.label(f"{tuning.speed:.2f}, {tuning.lives:.0f}, {tuning.level}")

    ui.Immediate(now, tools)
    app.root.add(ui.VBox(gap=0.0).options(anchor="full").add(menu, tabs.options(grow=1.0)))
    app.run()


def say_toast() -> None:
    ui.toast("A line that goes by itself")


if __name__ == "__main__":
    main()
