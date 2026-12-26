"""What moves by itself."""

import finlet as ui


def near(a: float, b: float) -> bool:
    return abs(a - b) < 0.001


def test_goals() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    b = ui.Button("b")
    app.root.add(b)
    b.opacity = 0.0
    b.animate(
        opacity=1.0,
        shift=(10.0, 20.0),
        seconds=1.0,
        ease="linear",
        on_done=lambda: heard.append("done"),
    )
    app.frame()
    app.frame(0.5)
    assert near(b.opacity, 0.5) and near(b.shift[0], 5.0) and near(b.shift[1], 10.0)
    b.animate(shift=(0.0, 0.0), seconds=0.5, ease="linear")  # (and nobody is told of the first)
    app.frame()
    app.frame(0.6)
    assert near(b.opacity, 1.0) and near(b.shift[0], 0.0) and len(heard) == 0
    b.animate(scale=0.5, seconds=0.1, on_done=b.destroy)
    app.frame()
    app.frame(0.2)
    assert not b.alive
    for bad in range(2):
        failed = False
        try:
            if bad == 0:
                app.root.animate()
            else:
                app.root.animate(opacity=0.0, ease="slow")
        except ValueError:
            failed = True
        assert failed
    app.end()


def test_steps() -> None:
    app = ui.TestApp()
    way: list[float] = []
    heard: list[str] = []
    c = ui.Panel()
    app.root.add(c)
    a = c.animate_with(lambda t: way.append(t), 1.0, "linear", times=0, back=True)
    app.frame()
    app.frame(0.75)
    app.frame(0.5)
    assert len(way) == 3 and near(way[1], 0.75) and near(way[2], 0.75)
    assert a.running
    a.stop()
    assert not a.running
    app.frame(1.0)
    assert len(way) == 3
    last = c.animate_with(lambda t: way.append(t), 0.1, on_done=lambda: heard.append("done"))
    app.frame()
    app.frame(1.0)
    assert way[-1] == 1.0 and heard == ["done"] and not last.running
    gone = c.animate_with(lambda t: way.append(t), 1.0)
    c.destroy()
    app.frame()
    assert not gone.running and way[-1] == 1.0
    assert near(ui.ease("in_out", 0.5), 0.5) and ui.ease("overshoot", 0.7) > 1.0
    app.end()


def test_off() -> None:
    app = ui.TestApp()
    ui.set_motion(False)
    b = ui.Button("b")
    app.root.add(b)
    b.animate(opacity=0.25, seconds=5.0, delay=5.0)
    app.frame()
    assert near(b.opacity, 0.25)
    app.end()


def main() -> None:
    test_goals()
    test_steps()
    test_off()
    print("motion: ok")


if __name__ == "__main__":
    main()
