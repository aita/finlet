"""Choosing a colour: ColorPicker, ColorField that opens one, and the ways to write a colour."""

from collections.abc import Callable

from _finlet import lib

from finlet.bitmap import Bitmap
from finlet.control import Control, HBox, Painter, UIEvent, VBox, adopt, rgb, setup
from finlet.field import NumberField, TextInput
from finlet.popup import Layer
from finlet.widgets import EditSpan, Label


def to_hsv(color: int) -> tuple[float, float, float]:
    """Hue, saturation and value, each 0 to 1."""
    r = float(color >> 24 & 255) / 255.0
    g = float(color >> 16 & 255) / 255.0
    b = float(color >> 8 & 255) / 255.0
    top = max(r, g, b)
    span = top - min(r, g, b)
    if span <= 0.0:
        return 0.0, 0.0, top
    if top == r:
        h = (g - b) / span
        if h < 0.0:
            h += 6.0
    elif top == g:
        h = (b - r) / span + 2.0
    else:
        h = (r - g) / span + 4.0
    return h / 6.0, span / top, top


def from_hsv(h: float, s: float, v: float, alpha: int = 255) -> int:
    h = (h - float(int(h))) * 6.0
    i = int(h)
    f = h - float(i)
    a = v * (1.0 - s)
    b = v * (1.0 - s * f)
    c = v * (1.0 - s * (1.0 - f))
    if i == 0:
        m = (v, c, a)
    elif i == 1:
        m = (b, v, a)
    elif i == 2:
        m = (a, v, c)
    elif i == 3:
        m = (a, b, v)
    elif i == 4:
        m = (c, a, v)
    else:
        m = (v, a, b)
    return rgb(int(round(m[0] * 255.0)), int(round(m[1] * 255.0)), int(round(m[2] * 255.0)), alpha)


def hex_text(color: int) -> str:
    """A colour as "#rrggbb", with the alpha after it when it is not opaque."""
    text = f"#{color >> 8 & 0xFFFFFF:06x}"
    alpha = color & 255
    return text if alpha == 255 else text + f"{alpha:02x}"


def read_hex(text: str) -> int | None:
    digits = text.strip().lower()
    if digits.startswith("#"):
        digits = digits[1:]
    if len(digits) == 3:
        digits = digits[0] * 2 + digits[1] * 2 + digits[2] * 2
    if len(digits) == 6:
        digits += "ff"
    if len(digits) != 8:
        return None
    for c in digits:
        if c not in "0123456789abcdef":
            return None
    return int(digits, 16)


_ramps: list[Bitmap] = []


def _ramp(i: int) -> Bitmap:
    """0: white that fades to the right; 1: black that fades to the top; 2: the hues, downwards."""
    if not _ramps or _ramps[0].width == 0:  # (or those of a program that ended)
        _ramps.clear()
        n = 64
        white = Bitmap(n, 1)
        black = Bitmap(1, n)
        hues = Bitmap(1, 6 * n)
        for k in range(n):
            white.fill(rgb(255, 255, 255, 255 - k * 255 // (n - 1)), k, 0, 1, 1)
            black.fill(rgb(0, 0, 0, k * 255 // (n - 1)), 0, k, 1, 1)
        for k in range(6 * n):
            hues.fill(from_hsv(float(k) / float(6 * n), 1.0, 1.0), 0, k, 1, 1)
        _ramps.append(white)
        _ramps.append(black)
        _ramps.append(hues)
    return _ramps[i]


class ColorArea(EditSpan):
    """The square of saturations and values, and the bar of hues at its right."""

    def __init__(self) -> None:
        super().__init__("ColorSwatch")
        self.hue = 0.0
        self.saturation = 0.0
        self.value = 0.0
        self.on_change: Callable[[], None] | None = None
        self._on_bar = False

    def content_size(self, width: float) -> tuple[float, float]:
        return 200.0, 150.0

    def _square(self) -> float:
        return max(self.width - 26.0, 1.0)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            self.begin_edit()
            self._on_bar = e.x > self._square() + 4.0
            self._pick(e)
            return True
        if e.kind == "drag" and e.button == "left":
            self._pick(e)
            return True
        if e.kind == "up" or e.kind == "cancel":
            self.end_edit()
            return True
        return e.kind == "drag_start" or e.kind == "click"

    def _pick(self, e: UIEvent) -> None:
        v = min(max(e.y / max(self.height, 1.0), 0.0), 1.0)
        if self._on_bar:
            self.hue = min(v, 0.9999)
        else:
            self.saturation = min(max(e.x / self._square(), 0.0), 1.0)
            self.value = 1.0 - v
        on_change = self.on_change
        if on_change is not None:
            on_change()

    def draw(self, p: Painter) -> None:
        w = self._square()
        h = self.height
        p.rect(0.0, 0.0, w, h, from_hsv(self.hue, 1.0, 1.0))
        p.bitmap(_ramp(0).id, 0.0, 0.0, w, h)
        p.bitmap(_ramp(1).id, 0.0, 0.0, w, h)
        p.bitmap(_ramp(2).id, w + 8.0, 0.0, 18.0, h)
        x = self.saturation * w
        y = (1.0 - self.value) * h
        p.ring(x, y, 6.0, 2.0, 0x000000FF)
        p.ring(x, y, 5.0, 1.5, 0xFFFFFFFF)
        at = self.hue * h
        p.outline(w + 6.0, at - 3.0, 22.0, 6.0, 1.5, 0xFFFFFFFF, 2.0)


class ColorPicker(VBox):
    """A colour to choose: `on_change` hears each. `on_edit_end` comes when the user lets go."""

    def __init__(
        self,
        color: int = 0x000000FF,
        on_change: Callable[[int], None] | None = None,
        *,
        alpha: bool = True,
    ) -> None:
        super().__init__(gap=8.0)
        self._color = color
        self.on_change = on_change
        self.on_edit_end: Callable[[], None] | None = None
        area = ColorArea()
        text = TextInput(hex_text(color), max_length=9)
        percent = NumberField(100.0, 0.0, 100.0)
        text.columns = 5.0
        percent.columns = 2.0
        self.area = area
        self.hex = text
        self.alpha = percent
        area.on_change = self._from_area
        text.on_change = self._from_hex
        percent.on_value = self._from_alpha
        area.on_edit_end = self._ended
        text.on_edit_end = self._ended
        percent.on_edit_end = self._ended
        adopt(self.id, self.children, area)
        row = HBox(gap=8.0, align="center").add(text.options(grow=1.0))
        if alpha:
            row.add(percent, Label("%"))
        adopt(self.id, self.children, row)
        self.color = color

    @property
    def color(self) -> int:
        return self._color

    @color.setter
    def color(self, color: int) -> None:
        """The program's: `on_change` does not hear it."""
        self._color = color
        self._point(color)
        self.hex.text = hex_text(color)
        self.alpha.value = float(color & 255) / 2.55

    def _point(self, color: int) -> None:
        """Where the colour is in the area."""
        h, s, v = to_hsv(color)
        area = self.area
        if s > 0.0 and v > 0.0:  # (a grey has no hue: the bar stays)
            area.hue = h
        area.saturation = s
        area.value = v

    def _ended(self) -> None:
        on_edit_end = self.on_edit_end
        if on_edit_end is not None:
            on_edit_end()

    def _tell(self) -> None:
        on_change = self.on_change
        if on_change is not None:
            on_change(self._color)

    def _from_area(self) -> None:
        a = self.area
        self._color = from_hsv(a.hue, a.saturation, a.value, self._color & 255)
        self.hex.text = hex_text(self._color)
        self._tell()

    def _from_hex(self, text: str) -> None:
        c = read_hex(text)
        self.hex.set_state("invalid", c is None)
        if c is not None and c != self._color:
            self._color = c
            self._point(c)
            self.alpha.value = float(c & 255) / 2.55
            self._tell()

    def _from_alpha(self, percent: float) -> None:
        self._color = self._color & 0xFFFFFF00 | int(round(percent * 2.55))
        self.hex.text = hex_text(self._color)
        self._tell()


class ColorSwatch(Control):
    """A patch of a colour, to press."""

    def __init__(self, color: int, on_press: Callable[[int], None] | None = None) -> None:
        super().__init__(type_name="ColorSwatch")
        self.color = color
        self.on_press = on_press

    def content_size(self, width: float) -> tuple[float, float]:
        t = self.style_number("thickness", 24.0)
        return t, t

    def draw_color(self, p: Painter) -> None:
        w = self.width
        h = self.height
        radius = self.style_number("radius")
        if self.color & 255 != 255:
            p.rect(0.0, 0.0, w, h, 0xFFFFFFFF, radius)
            p.rect(w * 0.5, 0.0, w * 0.5, h * 0.5, 0xBBBBBBFF)
            p.rect(0.0, h * 0.5, w * 0.5, h * 0.5, 0xBBBBBBFF)
        p.rect(0.0, 0.0, w, h, self.color, radius)
        p.outline(
            0.0,
            0.0,
            w,
            h,
            self.style_number("border_width", 1.0),
            self.style_color("border_color"),
            radius,
        )

    def draw(self, p: Painter) -> None:
        self.draw_color(p)
        p.focus_ring(self, 0.0, 0.0, self.width, self.height)

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" or e.kind == "up":
            return e.button == "left"
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            on_press = self.on_press
            if on_press is not None:
                on_press(self.color)
            return True
        return False


class ColorField(ColorSwatch):
    """A colour that opens a ColorPicker when it is pressed."""

    def __init__(
        self,
        color: int = 0x000000FF,
        on_change: Callable[[int], None] | None = None,
        *,
        alpha: bool = True,
    ) -> None:
        super().__init__(color)
        self.on_change = on_change
        self.alpha = alpha
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)

    def open(self) -> Layer:
        def changed(c: int) -> None:
            self.color = c
            on_change = self.on_change
            if on_change is not None:
                on_change(c)

        layer = Layer()
        box = VBox()
        box.set_type("MenuPanel")
        box.takes_mouse = True
        box.set_padding(10.0, 10.0, 10.0, 10.0)
        box.add_child(ColorPicker(self.color, changed, alpha=self.alpha))
        x, y, w, h = self.window_rect
        layer.open(max(self.window, 0))
        layer.put(box, x, y, 0.0, h + 4.0)
        return layer

    def ui_event(self, e: UIEvent) -> bool:
        if (e.kind == "click" and e.button == "left") or e.kind == "confirm":
            self.open()
            return True
        return super().ui_event(e)
