"""What a paint program is made of: a canvas with layers, a pen, undo, files, and a second window
for the tools. A sample of the calls, not a paint program.

    snakehead run sketch.py          (in this folder; see ../../README.md)
"""

import finlet as ui

PICTURES = "Pictures|*.png;*.jpg;*.jpeg;*.bmp|All files|*.*"


class Sketch:
    def __init__(self, app: ui.App) -> None:
        self.app = app
        self.brush = ui.Brush(0x264653FF, 12.0)
        canvas = ui.Canvas(1200, 800)
        canvas.add_layer(name="Paper").bitmap.fill(0xFFFFFFFF)
        self.canvas = canvas
        self.layer = canvas.add_layer(name="Ink")
        self.names = ui.ListView(row_height=26.0)
        self.status = ui.Label("")
        self.before: ui.Bitmap | None = None  # the layer as it was before the stroke
        self.stroke: ui.Stroke | None = None
        self.history = ui.History(50)
        self.tools: ui.Window | None = None
        self.inner_tools: ui.InnerWindow | None = None  # in a browser, which has one window

    def connect(self) -> None:
        canvas = self.canvas
        canvas.on_begin = self.begin
        canvas.on_move = self.move
        canvas.on_end = self.end
        canvas.on_view = self.show_status
        canvas.brush_size = self.brush.size
        self.names.on_select = self.choose_layer
        self.show_layers()

    # ---- painting ----

    def begin(self, p: ui.PenPoint) -> None:
        self.before = self.layer.bitmap.copy()
        self.stroke = ui.Stroke(self.layer.bitmap, self.brush, p.x, p.y, p.pressure, smooth=True)

    def move(self, p: ui.PenPoint) -> None:
        stroke = self.stroke
        if stroke is not None:
            stroke.to(p.x, p.y, p.pressure)

    def end(self, p: ui.PenPoint) -> None:
        stroke = self.stroke
        before = self.before
        if stroke is None or before is None:
            return
        stroke.end()
        x, y, w, h = stroke.changed
        if w > 0 and h > 0:
            old = before.read(x, y, w, h)
            new = self.layer.bitmap.read(x, y, w, h)
            bitmap = self.layer.bitmap
            self.history.add(
                "Stroke",
                lambda: bitmap.write(x, y, w, h, old),
                lambda: bitmap.write(x, y, w, h, new),
            )
        before.free()
        self.stroke = None
        self.before = None

    # ---- layers ----

    def show_layers(self) -> None:
        """The top layer first, as painters list them."""
        layers = self.canvas.layers
        n = len(layers)
        self.names.items = [layers[n - 1 - i].name for i in range(n)]
        for i in range(n):
            if layers[n - 1 - i] is self.layer:
                self.names.selected = i
        self.names.refresh()

    def choose_layer(self, i: int) -> None:
        layers = self.canvas.layers
        self.layer = layers[len(layers) - 1 - i]

    def new_layer(self) -> None:
        self.layer = self.canvas.add_layer(name=f"Layer {len(self.canvas.layers)}")
        self.show_layers()

    # ---- files ----

    def open(self) -> None:
        ui.open_files(self.open_dropped, "Open a picture", PICTURES, self.app.main)

    def open_picture(self, path: str) -> None:
        try:
            picture = ui.load_bitmap(path)
        except ValueError:
            ui.message("Finlet cannot read this file.", "Open")
            return
        self.layer.bitmap.blend(picture)
        picture.free()

    def open_dropped(self, paths: list[str]) -> None:
        for path in paths:
            self.open_picture(path)

    def copy(self) -> None:
        flat = self.canvas.flatten()
        if not ui.copy_bitmap(flat):
            ui.toast("It could not be copied")
        flat.free()

    def pasted(self, picture: ui.Bitmap | None) -> None:
        if picture is None:
            ui.toast("There is no picture to paste")
            return
        self.new_layer()
        self.layer.bitmap.blend(picture)
        picture.free()

    def save(self) -> None:
        ui.save_file(
            self.save_picture, "Save as PNG", "sketch.png", "png", "PNG|*.png", self.app.main
        )

    def save_picture(self, path: str) -> None:
        flat = self.canvas.flatten()
        ui.toast("Saved" if flat.save(path) else "It could not be saved")
        flat.free()

    # ---- what shows ----

    def show_status(self) -> None:
        self.status.text = f"{self.canvas.zoom * 100.0:.0f} %"

    def set_size(self, size: float) -> None:
        self.brush.size = size
        self.canvas.brush_size = size

    def set_color(self, color: int) -> None:
        self.brush.color = color

    def set_eraser(self, on: bool) -> None:
        self.brush.blend = "erase" if on else "normal"

    def open_tools(self) -> None:
        """The brush in a window of its own, above the main one."""
        tools = self.tools
        if tools is not None and tools.is_open:
            tools.raise_up()
            return
        inner = self.inner_tools
        if inner is not None:
            inner.visible = True
            inner.bring_to_front()
            return
        box = ui.VBox(gap=10.0).options(padding=4.0)
        box.add(
            ui.ColorPicker(self.brush.color, self.set_color),
            ui.Label("Size"),
            ui.Slider(self.brush.size, 1.0, 100.0, 1.0, self.set_size),
            ui.Checkbox("Eraser", self.brush.blend == "erase", self.set_eraser),
        )
        if self.app.can_open_windows:
            main = self.app.main
            w = self.app.open_window("Brush", 250.0, 330.0, x=24.0, y=64.0, parent=main)
            w.root.add(box.options(anchor="full", padding=12.0))
            self.tools = w
        else:
            inside = ui.InnerWindow("Brush", box, x=24.0, y=64.0, on_close=self.hide_tools)
            self.app.root.add(inside)
            self.inner_tools = inside

    def hide_tools(self) -> None:
        inner = self.inner_tools
        if inner is not None:
            inner.visible = False

    def build(self) -> None:
        self.connect()
        app = self.app
        canvas = self.canvas
        menu = ui.MenuBar()
        menu.add_menu(
            "File",
            [
                ui.MenuItem("Open...", self.open, shortcut="ctrl+o"),
                ui.MenuItem("Save as PNG...", self.save, shortcut="ctrl+s"),
                ui.separator(),
                ui.MenuItem("Quit", app.quit),
            ],
        )
        undo = self.history.undo_action()
        redo = self.history.redo_action()
        redo.listen("ctrl+y")
        menu.add_menu(
            "Edit",
            [
                undo,
                redo,
                ui.separator(),
                ui.MenuItem("Copy", self.copy, shortcut="ctrl+c"),
                ui.MenuItem(
                    "Paste as a layer", lambda: ui.paste_bitmap(self.pasted), shortcut="ctrl+v"
                ),
            ],
        )
        menu.add_menu(
            "View",
            [
                ui.MenuItem("Brush", self.open_tools, shortcut="f5"),
                ui.MenuItem("Whole picture", canvas.fit, shortcut="ctrl+0"),
            ],
        )
        side = ui.VBox(gap=8.0).options(padding=8.0)
        side.add(
            ui.Label("Layers"),
            self.names.options(grow=1.0),
            ui.Button("New layer", self.new_layer),
            ui.HBox(gap=8.0).add(
                undo.button(ui.Button("Undo")).options(grow=1.0),
                redo.button(ui.Button("Redo")).options(grow=1.0),
            ),
            self.status,
        )
        panel = ui.Panel().add(side.options(anchor="full"))
        split = ui.Split("row")
        split.add_pane(canvas)
        split.add_pane(panel, 0.0, 180.0)
        app.root.add(ui.VBox(gap=0.0).options(anchor="full").add(menu, split.options(grow=1.0)))
        app.root.on_files = self.open_dropped
        self.open_tools()


def main() -> None:
    app = ui.App("Sketch", 1000.0, 680.0)
    Sketch(app).build()
    app.run()


if __name__ == "__main__":
    main()
