"""Pixels that a program changes: Bitmap, the brush that paints on it, and the controls that show
bitmaps: Picture, and Canvas to paint on."""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.app import Window, animate, end_hooks, hooks
from finlet.control import (
    CALL_DRAW_OVER,
    CALL_USUAL,
    Control,
    Painter,
    UIEvent,
    color,
    get_text,
    name_index,
    no_calls,
    put_text,
    setup,
)

BLENDS: Final = ("normal", "erase", "multiply", "screen", "add", "replace")


class Bitmap:
    """A picture in memory: RGBA. Drawing it shows what was last painted. `free` gives its memory
    back; until then it stays."""

    def __init__(self, width: int, height: int, *, smooth: bool = True) -> None:
        self.id: int = (
            lib.fin_bitmap_new(width, height, 1 if smooth else 0) if width > 0 and height > 0 else 0
        )
        self.smooth = smooth
        self.resource = ""
        """The program's own name for it: `to_json` writes that in place of the picture."""
        self.uri = ""
        """The file it is from, until it is painted on: written if there is no `resource`."""
        if width > 0 and self.id == 0:
            raise ValueError(f"no bitmap can be {width} x {height}")

    def _take(self, number: int) -> None:
        self.id = number

    @property
    def width(self) -> int:
        w: int = lib.fin_bitmap_width(self.id)
        return w

    @property
    def height(self) -> int:
        h: int = lib.fin_bitmap_height(self.id)
        return h

    def free(self) -> None:
        lib.fin_bitmap_free(self.id)
        self.id = 0

    def pixel(self, x: int, y: int) -> int:
        """Its colour, 0xRRGGBBAA; 0 outside."""
        c: int = lib.fin_bitmap_pixel(self.id, x, y)
        return c

    def fill(
        self,
        color: int,
        x: int = 0,
        y: int = 0,
        width: int = 1 << 20,
        height: int = 1 << 20,
        blend: str = "replace",
    ) -> None:
        """Fills a rectangle, or all of it."""
        self.uri = ""
        lib.fin_bitmap_fill(self.id, x, y, width, height, color, name_index(BLENDS, blend, "blend"))

    def flood(self, x: int, y: int, color: int, tolerance: int = 0) -> None:
        """Colours the area of like colour around a point; `tolerance` 0 to 255."""
        self.uri = ""
        lib.fin_bitmap_flood(self.id, x, y, color, tolerance)

    def blend(
        self,
        other: "Bitmap",
        x: int = 0,
        y: int = 0,
        opacity: float = 1.0,
        blend: str = "normal",
        *,
        from_x: int = 0,
        from_y: int = 0,
        width: int = 1 << 20,
        height: int = 1 << 20,
    ) -> None:
        """Puts another bitmap, or a part of it, on this one: to flatten layers, copy and paste."""
        self.uri = ""
        mode = name_index(BLENDS, blend, "blend")
        lib.fin_bitmap_blend(self.id, x, y, other.id, from_x, from_y, width, height, opacity, mode)

    def copy(self) -> "Bitmap":
        new = Bitmap(self.width, self.height)
        new.blend(self, blend="replace")
        return new

    def read(self, x: int, y: int, width: int, height: int) -> bytes:
        """A part's pixels, four bytes each: red, green, blue, alpha. To keep for an undo step."""
        out = ffi.new("unsigned char[]", max(width * height * 4, 1))
        if lib.fin_bitmap_read(self.id, x, y, width, height, out) == 0:
            raise ValueError("the part is not inside the bitmap")
        return bytes(ffi.buffer(out, width * height * 4))

    def write(self, x: int, y: int, width: int, height: int, pixels: bytes) -> None:
        """Puts back what `read` gave."""
        self.uri = ""
        if (
            len(pixels) != width * height * 4
            or lib.fin_bitmap_write(self.id, x, y, width, height, pixels) == 0
        ):
            raise ValueError("the part is not inside the bitmap, or the bytes are not its size")

    def to_base64(self) -> str:
        """A PNG file of it, as text; "" when it is empty."""
        text = lib.fin_bitmap_base64(self.id)
        return "" if text == ffi.NULL else ffi.string(text).decode()

    def save(self, path: str) -> bool:
        """Writes a PNG file."""
        ok: int = lib.fin_bitmap_save(self.id, path.encode())
        return ok != 0


def load_bitmap(path: str, smooth: bool = True) -> Bitmap:
    """A PNG, JPEG, BMP or GIF file."""
    n: int = lib.fin_bitmap_load(path.encode(), 1 if smooth else 0)
    if n == 0:
        raise ValueError(f"no picture that Finlet can read: {path}")
    b = Bitmap(0, 0, smooth=smooth)
    b._take(n)
    b.uri = path.replace("\\", "/")
    return b


def decode_bitmap(file: bytes, smooth: bool = True) -> Bitmap:
    """`load_bitmap` of a picture file's bytes, which the program has read (out of its own archive,
    or with its engine's loader). For pixels: `Bitmap(width, height).write(...)`."""
    n: int = lib.fin_bitmap_decode(file, len(file), 1 if smooth else 0)
    if n == 0:
        raise ValueError("no picture that Finlet can read")
    b = Bitmap(0, 0, smooth=smooth)
    b._take(n)
    return b


def copy_bitmap(bitmap: Bitmap) -> bool:
    """Puts a picture on the clipboard. False: the system would not have it."""
    done: int = lib.fin_copy_bitmap(bitmap.id)
    return done != 0


_pasting: list[Callable[[Bitmap | None], None]] = []


def paste_bitmap(done: Callable[[Bitmap | None], None], window: Window | None = None) -> None:
    """Asks for the clipboard's picture; `done` gets it a little later, or None when there is none."""
    lib.fin_ask_bitmap(window.number if window is not None else 0)
    _pasting.clear()
    _pasting.append(done)


def _pasted() -> None:
    if len(_pasting) == 0:
        return
    n: int = lib.fin_asked_bitmap(1)
    if n < 0:
        return
    done = _pasting.pop()
    if n == 0:
        done(None)
        return
    b = Bitmap(0, 0)
    b._take(n)
    done(b)


hooks.append(_pasted)


def _forget_pasting() -> None:
    _pasting.clear()


end_hooks.append(_forget_pasting)


def bitmap_from_base64(text: str, smooth: bool = True) -> Bitmap:
    """What `Bitmap.to_base64` gave, or any picture file as base64."""
    n: int = lib.fin_bitmap_from_base64(text.encode(), 1 if smooth else 0)
    if n == 0:
        raise ValueError(ffi.string(lib.fin_error()).decode())
    b = Bitmap(0, 0, smooth=smooth)
    b._take(n)
    return b


class Brush:
    """What a stroke paints with. `size` is its diameter in pixels; with a pen, `thin` is the
    part of it that is left at no pressure."""

    def __init__(
        self,
        color: int = 0x000000FF,
        size: float = 8.0,
        *,
        hardness: float = 0.8,
        spacing: float = 0.15,
        flow: float = 1.0,
        blend: str = "normal",
        thin: float = 0.1,
    ) -> None:
        self.color = color
        self.size = size
        self.hardness = hardness
        self.spacing = spacing
        self.flow = flow
        self.blend = blend
        self.thin = thin

    def diameter(self, pressure: float) -> float:
        return self.size * (self.thin + (1.0 - self.thin) * min(max(pressure, 0.0), 1.0))


class Stroke:
    """A line painted from point to point, as thick as the pen presses. `changed` is what it
    painted so far: x, y, width, height.

    A `smooth` one rounds the corners between the points. It stays half a step behind the last
    point until `end`."""

    def __init__(
        self,
        bitmap: Bitmap,
        brush: Brush,
        x: float,
        y: float,
        pressure: float = 1.0,
        *,
        smooth: bool = False,
    ) -> None:
        self.bitmap = bitmap
        bitmap.uri = ""
        self.brush = brush
        self.x = x
        self.y = y
        self.pressure = pressure
        self.carry = 0.0
        self.left = x
        self.top = y
        self.right = x
        self.bottom = y
        self.smooth = smooth
        self.next_x = x  # the last point, which a smooth one has not come to yet
        self.next_y = y
        self.next_pressure = pressure
        self._paint(x, y, x, y, pressure)

    def to(self, x: float, y: float, pressure: float = 1.0) -> None:
        if self.smooth:
            cx = self.next_x
            cy = self.next_y
            between = (self.next_pressure + pressure) * 0.5
            self._paint(cx, cy, (cx + x) * 0.5, (cy + y) * 0.5, between)
        else:
            self._paint(x, y, x, y, pressure)
        self.next_x = x
        self.next_y = y
        self.next_pressure = pressure

    def end(self) -> None:
        """Brings a smooth one to the last point."""
        if self.x != self.next_x or self.y != self.next_y:
            self._paint(self.next_x, self.next_y, self.next_x, self.next_y, self.next_pressure)

    def _paint(self, cx: float, cy: float, x: float, y: float, pressure: float) -> None:
        """On to a point, straight or towards (cx, cy) first."""
        b = self.brush
        lib.fin_brush(b.color, b.hardness, b.spacing, b.flow, name_index(BLENDS, b.blend, "blend"))
        d0 = b.diameter(self.pressure)
        d1 = b.diameter(pressure)
        n = self.bitmap.id
        if cx == x and cy == y:
            self.carry = lib.fin_bitmap_stroke(n, self.x, self.y, d0, x, y, d1, self.carry)
        else:
            self.carry = lib.fin_bitmap_curve(n, self.x, self.y, d0, cx, cy, x, y, d1, self.carry)
        r = max(d0, d1) * 0.5 + 1.0
        self.left = min(self.left, x - r, self.x - r, cx - r)
        self.top = min(self.top, y - r, self.y - r, cy - r)
        self.right = max(self.right, x + r, self.x + r, cx + r)
        self.bottom = max(self.bottom, y + r, self.y + r, cy + r)
        self.x = x
        self.y = y
        self.pressure = pressure

    @property
    def changed(self) -> tuple[int, int, int, int]:
        x = max(int(self.left), 0)
        y = max(int(self.top), 0)
        r = min(int(self.right) + 1, self.bitmap.width)
        b = min(int(self.bottom) + 1, self.bitmap.height)
        return x, y, max(r - x, 0), max(b - y, 0)


class Picture(Control):
    """Shows a bitmap. `fit`: "contain" (all of it), "cover" (no gaps), "stretch" or "none"."""

    def __init__(
        self, bitmap: Bitmap | None = None, fit: str = "contain", tint: int = 0xFFFFFFFF
    ) -> None:
        super().__init__(kind="Picture")
        self._bitmap = bitmap
        give_bitmap(self.id, bitmap)
        put_text(self.id, "fit", fit)
        put_text(self.id, "tint", f"#{tint:08x}")
        if type(self) is Picture:
            no_calls(self.id)

    @property
    def bitmap(self) -> Bitmap | None:
        return self._bitmap

    @bitmap.setter
    def bitmap(self, bitmap: Bitmap | None) -> None:
        if bitmap is not self._bitmap:
            self._bitmap = bitmap
            give_bitmap(self.id, bitmap)

    @property
    def fit(self) -> str:
        return get_text(self.id, "fit")

    @fit.setter
    def fit(self, value: str) -> None:
        put_text(self.id, "fit", value)

    @property
    def tint(self) -> int:
        return color(get_text(self.id, "tint"))

    @tint.setter
    def tint(self, value: int) -> None:
        put_text(self.id, "tint", f"#{value:08x}")


def give_bitmap(control: int, bitmap: Bitmap | None) -> None:
    """The picture of a Picture or a PictureButton."""
    lib.fin_widget_set_bitmap(control, bitmap.id if bitmap is not None else 0)


class CanvasLayer:
    """A bitmap of a Canvas, over the ones before it."""

    def __init__(self, bitmap: Bitmap, name: str = "") -> None:
        self.bitmap = bitmap
        self.name = name
        self.visible = True
        self.opacity = 1.0


class PenPoint:
    """Where the pen, finger or mouse is on a Canvas, in its pixels."""

    def __init__(self, x: float, y: float, pressure: float, device: str, event: UIEvent) -> None:
        self.x = x
        self.y = y
        self.pressure = pressure
        self.device = device
        self.event = event


class Canvas(Control):
    """A picture to paint on: layers, seen from near or far.

    The program paints in `on_begin`, `on_move` and `on_end`, which get every point that the
    system saw, also those between two frames. The wheel zooms (with Shift or without `zooms`, it
    moves); the middle button, or Space with the left, moves the view.
    """

    def __init__(self, width: int, height: int) -> None:
        super().__init__(type_name="Canvas", calls=CALL_USUAL | CALL_DRAW_OVER)
        self.canvas_width = width
        self.canvas_height = height
        self.layers: list[CanvasLayer] = []
        self.on_begin: Callable[[PenPoint], None] | None = None
        self.on_move: Callable[[PenPoint], None] | None = None
        self.on_end: Callable[[PenPoint], None] | None = None
        self.on_cancel: Callable[[], None] | None = None
        self.on_view: Callable[[], None] | None = None
        self.on_overlay: Callable[[Painter], None] | None = None
        """Draws over the picture, in the control's space (`to_control`): a selection, guides."""
        self.brush_size = 0.0  # shown as a ring at the pointer; 0: none
        self.zooms = True
        self.zoom = 1.0
        self.view_x = 0.0  # where the picture's corner is
        self.view_y = 0.0
        self.painting = False
        self._fitted = False
        self._panning = False
        self._space = False
        self._last_x = 0.0
        self._last_y = 0.0
        setup(self.id, lib.FIN_FOCUSABLE, 1.0)
        setup(self.id, lib.FIN_CLIPS, 1.0)

    def add_layer(self, bitmap: Bitmap | None = None, name: str = "") -> CanvasLayer:
        layer = CanvasLayer(
            bitmap if bitmap is not None else Bitmap(self.canvas_width, self.canvas_height), name
        )
        self.layers.append(layer)
        return layer

    def flatten(self, background: int = 0) -> Bitmap:
        """The layers that show, as one new bitmap: to save it."""
        out = Bitmap(self.canvas_width, self.canvas_height)
        if background != 0:
            out.fill(background)
        for layer in self.layers:
            if layer.visible:
                out.blend(layer.bitmap, opacity=layer.opacity)
        return out

    # ---- the view ----

    def to_picture(self, x: float, y: float) -> tuple[float, float]:
        return (x - self.view_x) / self.zoom, (y - self.view_y) / self.zoom

    def to_control(self, x: float, y: float) -> tuple[float, float]:
        return self.view_x + x * self.zoom, self.view_y + y * self.zoom

    def _viewed(self) -> None:
        on_view = self.on_view
        if on_view is not None:
            on_view()

    def fit(self) -> None:
        """Shows all of the picture."""
        self._fit()
        self._viewed()

    def _fit(self) -> None:
        w = self.width
        h = self.height
        room = 16.0
        self.zoom = max(
            min(
                (w - 2.0 * room) / float(self.canvas_width),
                (h - 2.0 * room) / float(self.canvas_height),
            ),
            0.02,
        )
        self.center()

    def center(self) -> None:
        self.view_x = float(round((self.width - float(self.canvas_width) * self.zoom) * 0.5))
        self.view_y = float(round((self.height - float(self.canvas_height) * self.zoom) * 0.5))

    def zoom_at(self, zoom: float, x: float, y: float) -> None:
        """Zooms, with the picture staying put under a point of the control."""
        px, py = self.to_picture(x, y)
        self.zoom = min(max(zoom, 0.02), 64.0)
        self.view_x = x - px * self.zoom
        self.view_y = y - py * self.zoom
        self._viewed()

    # ---- input ----

    def _point(self, e: UIEvent) -> PenPoint:
        x, y = self.to_picture(e.x, e.y)
        pressure = e.pressure if e.pointer_kind == "pen" else 1.0
        return PenPoint(x, y, pressure, e.pointer_kind, e)

    def ui_event(self, e: UIEvent) -> bool:
        kind = e.kind
        if kind == "down":
            self.grab_focus()
            self._last_x = e.x
            self._last_y = e.y
            if e.button == "middle" or (e.button == "left" and self._space):
                self._panning = True
                self.set_cursor("move")
                return True
            if e.button != "left" or self.painting:
                return False
            self.painting = True
            on_begin = self.on_begin
            if on_begin is not None:
                on_begin(self._point(e))
            return True
        if kind == "drag":
            if self._panning:
                self.view_x += e.x - self._last_x
                self.view_y += e.y - self._last_y
                self._last_x = e.x
                self._last_y = e.y
                self._viewed()
            elif self.painting and e.button == "left":
                on_move = self.on_move
                if on_move is not None:
                    on_move(self._point(e))
            return True
        if kind == "up" or kind == "cancel":
            if self._panning:
                self._panning = False
                self.set_cursor("")
            elif self.painting and (e.button == "left" or kind == "cancel"):
                self.painting = False
                on_cancel = self.on_cancel
                on_end = self.on_end
                if kind == "cancel" and on_cancel is not None:
                    on_cancel()
                elif on_end is not None:
                    on_end(self._point(e))
            return True
        if kind == "wheel":
            if self.zooms and not e.shift:
                self.zoom_at(self.zoom * pow(1.2, e.delta_y), e.x, e.y)
            else:
                self.view_x += (e.delta_y if e.shift else e.delta_x) * 40.0
                self.view_y += 0.0 if e.shift else e.delta_y * 40.0
                self._viewed()
            return True
        if kind == "key" and e.key == "space":
            self._space = True
            return True
        if (kind == "key_up" and e.key == "space") or kind == "blur":
            self._space = False
            return False
        # (No drag and drop, nor a menu by a long press, starts on it.)
        return kind == "drag_start" or kind == "long_press" or kind == "click" or kind == "confirm"

    # ---- drawing ----

    def draw(self, p: Painter) -> None:
        if not self._fitted and self.width > 40.0:
            self._fitted = True
            self._fit()
            _fitted.append(self)  # (`on_view` may change the controls)
            animate()
        w = self.width
        h = self.height
        p.box(self, "", 0.0, 0.0, w, h)
        x = self.view_x
        y = self.view_y
        pw = float(self.canvas_width) * self.zoom
        ph = float(self.canvas_height) * self.zoom
        self._draw_checks(p, max(x, 0.0), max(y, 0.0), min(x + pw, w), min(y + ph, h))
        for layer in self.layers:
            if layer.visible and layer.opacity > 0.0:
                tint = 0xFFFFFF00 | int(round(min(layer.opacity, 1.0) * 255.0))
                b = layer.bitmap
                p.bitmap(b.id, x, y, float(b.width) * self.zoom, float(b.height) * self.zoom, tint)

    def _draw_checks(self, p: Painter, x0: float, y0: float, x1: float, y1: float) -> None:
        """What shows through where the picture is transparent."""
        if x1 <= x0 or y1 <= y0:
            return
        p.rect(x0, y0, x1 - x0, y1 - y0, 0xFFFFFFFF)
        size = 12.0
        y = y0
        odd = False
        while y < y1:
            x = x0 + (size if odd else 0.0)
            while x < x1:
                p.rect(x, y, min(size, x1 - x), min(size, y1 - y), 0xDDDDDDFF)
                x += 2.0 * size
            y += size
            odd = not odd

    def draw_over(self, p: Painter) -> None:
        on_overlay = self.on_overlay
        if on_overlay is not None:
            on_overlay(p)
        if self.brush_size > 0.0 and (self.hovered or self.painting) and not self._panning:
            at = ffi.new("fin_vec2 *")
            if lib.fin_pointer_at(self.id, 0, at) != 0:
                r = max(self.brush_size * self.zoom * 0.5, 2.0)
                x: float = at.x
                y: float = at.y
                p.ring(x, y, r + 1.0, 1.0, 0x00000090)
                p.ring(x, y, r, 1.0, 0xFFFFFFD0)


_fitted: list[Canvas] = []  # those that a draw fitted, whose `on_view` is still to hear it


def tell_fitted() -> None:
    while _fitted:
        canvas = _fitted.pop(0)
        if canvas.alive:
            canvas._viewed()


hooks.append(tell_fitted)


def _forget_fitted() -> None:
    _fitted.clear()


end_hooks.append(_forget_fitted)
