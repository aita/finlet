"""Text whose parts look different, and its links."""

import finlet as ui


def test_markup() -> None:
    app = ui.TestApp()
    heard: list[str] = []
    t = ui.RichText("a **b** [link](there)", lambda v: heard.append(v), align="right")
    app.root.add(ui.VBox().options(anchor="full").add(t))
    app.frame()
    assert t.text == "a b link" and t.markup == "a **b** [link](there)"
    app.click(t.width - 3.0, 5.0)
    assert heard == ["there"]
    app.click(2.0, 5.0)  # beside the link
    assert heard == ["there"]
    t.follow("by the program")
    assert heard[1] == "by the program"
    t.markup = "none"
    assert t.text == "none"
    app.end()


def test_spans() -> None:
    app = ui.TestApp()
    t = ui.RichText(align="center")
    app.root.add(ui.VBox().add(t))
    t.set_spans(
        [
            ui.Span("wrong", underline="wavy", underline_color=0xFF0000FF),
            ui.Span(" 正しい", bold=True, size=30.0, link="x"),
        ]
    )
    app.frame()
    assert t.text == "wrong 正しい" and t.markup == "" and t.align == "center"
    assert t.height >= 30.0 and len(t.spans) == 2
    failed = False
    try:
        ui.Span("a", underline="twice")
    except ValueError:
        failed = True
    assert failed
    t.markup = "x"
    assert len(t.spans) == 0
    app.end()


def test_file() -> None:
    app = ui.TestApp()
    a = ui.RichText("some **bold**", align="right").options(name="a")
    b = ui.RichText().options(name="b")
    b.set_spans([ui.Span("one", code=True, color=0x112233FF, link="u"), ui.Span("two", size=20.0)])
    text = ui.to_json(ui.VBox().add(a, b))
    assert '"#112233ff"' in text and "focusable" not in text
    form = ui.from_json(text)
    c, d = form.control("a"), form.control("b")
    assert isinstance(c, ui.RichText) and isinstance(d, ui.RichText)
    assert c.markup == "some **bold**" and c.align == "right" and len(c.spans) == 0
    assert d.text == "onetwo" and d.spans[0].code and d.spans[0].link == "u"
    assert d.spans[0].color == 0x112233FF and d.spans[1].size == 20.0
    assert ui.to_json(form.root) == text
    app.end()


def main() -> None:
    test_markup()
    test_spans()
    test_file()
    print("rich: ok")


if __name__ == "__main__":
    main()
