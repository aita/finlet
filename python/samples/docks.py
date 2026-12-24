"""Panels to drag about: along the edges, into tabs, or floating. A layout is kept as text.

snakehead run docks.py          (in this folder; see ../../README.md)
"""

import finlet as ui


class Desk:
    def __init__(self, app: ui.App) -> None:
        self.app = app
        self.kept = ""  # a layout, as text: a program would write it to a file
        self.note = ui.Label("Drag a tab.").options(anchor="center")
        middle = ui.Panel()
        middle.add(self.note)
        self.docks = ui.DockSpace(middle)
        self.colors = ui.DockPanel("Colors", ui.ColorPicker(0x2A9D8FFF))
        self.layers = ui.DockPanel("Layers", ui.ListView(["Ink", "Paint", "Paper"]), closable=True)
        self.log = ui.DockPanel("Log", ui.ListView([f"Line {i}" for i in range(50)]), closable=True)
        self.brush = ui.DockPanel(
            "Brush", ui.VBox(gap=6.0).add(ui.Label("Size"), ui.Slider(12.0, 1.0, 100.0))
        )

    def arrange(self) -> None:
        docks = self.docks
        docks.dock(self.layers, "left")
        docks.tab(self.brush, self.layers)
        docks.dock(self.colors, "right")
        docks.dock(self.log, "bottom")
        docks.set_side_size("right", 250.0)

    def build(self) -> None:
        bar = ui.MenuBar()
        view = [self.show_item(p) for p in [self.colors, self.layers, self.log, self.brush]]
        view.append(ui.separator())
        view.append(ui.MenuItem("Keep this layout", self.keep))
        view.append(ui.MenuItem("The kept layout", self.bring_back))
        bar.add_menu("View", view)
        column = ui.VBox(gap=0.0).add(bar, self.docks.options(grow=1.0))
        self.app.root.add(column.options(anchor="full"))
        self.arrange()
        self.keep()
        self.docks.on_change = self.changed

    def show_item(self, panel: ui.DockPanel) -> ui.MenuItem:
        return ui.MenuItem(panel.title, lambda: self.docks.show(panel))

    def keep(self) -> None:
        self.kept = self.docks.save_layout()

    def bring_back(self) -> None:
        self.docks.load_layout(self.kept)

    def changed(self) -> None:
        k = self.docks
        self.note.text = (
            f"{len(k.stacks)} stacks, {len(k.floats)} floating, {len(k.outside)} in windows"
        )


def main() -> None:
    app = ui.App("Docks", 900.0, 600.0)
    desk = Desk(app)
    desk.build()
    app.run()


if __name__ == "__main__":
    main()
