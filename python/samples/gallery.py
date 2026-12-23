"""Every widget of Finlet in one window.

snakehead run gallery.py          (in this folder; see ../../README.md)
"""

import finlet as ui


class Tuning:
    def __init__(self) -> None:
        self.speed = 0.5
        self.lives = 3.0
        self.fast = True
        self.level = "easy"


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
    return ui.Split("row", rows, tree)


def colors_page() -> ui.Control:
    return ui.HBox(gap=16.0, align="start").add(ui.ColorPicker(0xE07A5FFF).options(width=260.0))


def main() -> None:
    app = ui.App("Finlet gallery", 860.0, 560.0)
    tuning = Tuning()
    light = ui.MenuItem("Light theme")

    def switch_theme() -> None:
        light.checked = not light.checked
        ui.set_theme(ui.default_theme(light.checked))

    light.on_press = switch_theme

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
            ui.MenuItem("New window", second_window, shortcut="ctrl+n"),
            ui.MenuItem("Toast", say_toast, shortcut="ctrl+t"),
            ui.separator(),
            ui.MenuItem("Quit", ask, shortcut="ctrl+q"),
        ],
    )
    menu.add_menu(
        "View", [light, ui.MenuItem("More", items=[ui.MenuItem("Of the same", enabled=False)])]
    )

    tabs = ui.Tabs()
    tabs.add_page(ui.TabPage("Values", values_page()))
    tabs.add_page(ui.TabPage("Lists", lists_page()))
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
