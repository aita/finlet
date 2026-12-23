import finlet as ui


def main() -> None:
    app = ui.App("Finlet", 480.0, 360.0)
    label = ui.Label("Hello, 日本語")
    group = ui.RadioGroup("two")
    box = ui.VBox(gap=8.0).options(anchor="full", padding=16.0)
    box.add(
        label,
        ui.Button("Press me", lambda: print("pressed")),
        ui.Checkbox("Check", True),
        ui.Toggle("Switch", True),
        ui.HBox(gap=8.0).add(ui.RadioButton("one", group), ui.RadioButton("two", group)),
        ui.Slider(0.4),
        ui.ProgressBar(0.6),
    )
    app.root.add(ui.Panel().options(anchor="full"), box)
    for i in range(3):
        app.step(0.05)
    print(app.renderer, app.main.save_picture("one.png"))
    app.end()


if __name__ == "__main__":
    main()
