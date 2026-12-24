"""Plot: lines, points and bars over two axes, that the user moves and zooms."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.control import Control, Painter, TextLook, UIEvent, setup

COLORS: Final = (0x4D9DE0FF, 0xE15554FF, 0xE1BC29FF, 0x3BB273FF, 0x9B6FD4FF, 0xF08A4BFF)


class Series:
    """What a Plot shows: "line", "points" or "bars". `color` 0: one of the plot's."""

    def __init__(
        self, kind: str, name: str, xs: list[float], ys: list[float], color: int, size: float
    ) -> None:
        self.kind = kind
        self.name = name
        self.xs = xs
        self.ys = ys
        self.color = color
        self.size = size
        self.visible = True


def tick_step(span: float, count: float) -> float:
    """A round step (1, 2 or 5 times a power of ten) that makes about so many of the span."""
    if span <= 0.0 or count <= 0.0 or not math.isfinite(span):
        return 1.0
    rough = span / count
    power = math.pow(10.0, math.floor(math.log10(rough)))
    for m in (1.0, 2.0, 5.0):
        if m * power >= rough:
            return m * power
    return 10.0 * power


def ticks(low: float, high: float, step: float) -> list[float]:
    """The multiples of the step from low to high."""
    first = math.ceil(low / step) * 1.0
    # (Counted, since a step may be too small to change a big number.)
    count = min(max(high / step - first, -1.0), 1000.0)
    return [(first + float(i)) * step for i in range(int(math.floor(count)) + 1)]


def apart(low: float, high: float) -> tuple[float, float]:
    """The two, or as far around them as numbers of that size need to differ."""
    big = max(abs(low), abs(high))
    if high - low > big * 1.0e-13:
        return low, high
    by = max(0.5, big * 1.0e-12)
    return low - by, max(low, high) + by


def cut_line(
    ax: float, ay: float, bx: float, by: float, far: float
) -> tuple[float, float, float, float] | None:
    """The part of a line that is in the square from -far to far; None: it does not come there."""
    dx = bx - ax
    dy = by - ay
    begin = 0.0
    end = 1.0
    for way, room in ((-dx, ax + far), (dx, far - ax), (-dy, ay + far), (dy, far - ay)):
        if way == 0.0:
            if room < 0.0:
                return None
        elif way < 0.0:
            begin = max(begin, room / way)
        else:
            end = min(end, room / way)
    if begin > end:
        return None
    return ax + dx * begin, ay + dy * begin, ax + dx * end, ay + dy * end


def tick_text(value: float, step: float) -> str:
    """A number with as many digits as the step asks for."""
    if abs(value) < step * 0.001:
        value = 0.0
    if abs(value) >= 1.0e6 or step < 1.0e-5:
        return f"{value:.3g}"
    digits = max(0, -int(math.floor(math.log10(step) + 0.0001)))
    return f"{value:.{digits}f}"


class Plot(Control):
    """Series of numbers. The wheel zooms (with Shift along x, with Alt along y), a drag moves, a
    double click shows all, and a click on a name hides that series.

    `axes=False` leaves only the series: a small graph in a line of text. After changing the lists
    of a series, nothing needs to be called: they are read at each drawing.
    """

    def __init__(self, *, axes: bool = True, legend: bool = True, moves: bool = True) -> None:
        super().__init__(type_name="Plot")
        self.axes = axes
        self.legend = legend
        self.moves = moves
        self.series: list[Series] = []
        self.on_view: Callable[[], None] | None = None
        self.fits = True  # the view follows the numbers, until the user moves it
        self.view = (0.0, 0.0, 1.0, 1.0)  # x and y at the left bottom, and at the right top
        self.low: float | None = None  # where y begins and ends while it fits; None: as it needs
        self.high: float | None = None
        self._last_x = 0.0
        self._last_y = 0.0
        self._panning = False
        self._names: list[tuple[float, float, float, float]] = []  # where the legend's lines are
        setup(self.id, lib.FIN_CLIPS, 1.0)

    # ---- what it shows ----

    def _add(self, s: Series) -> Series:
        if len(s.xs) != len(s.ys):
            raise ValueError("a series needs as many x as y")
        self.series.append(s)
        return s

    def line(
        self,
        ys: list[float],
        xs: list[float] | None = None,
        *,
        name: str = "",
        color: int = 0,
        width: float = 1.5,
    ) -> Series:
        return self._add(Series("line", name, _places(xs, ys), ys, color, width))

    def points(
        self,
        ys: list[float],
        xs: list[float] | None = None,
        *,
        name: str = "",
        color: int = 0,
        radius: float = 3.0,
    ) -> Series:
        return self._add(Series("points", name, _places(xs, ys), ys, color, radius))

    def bars(
        self,
        ys: list[float],
        xs: list[float] | None = None,
        *,
        name: str = "",
        color: int = 0,
        width: float = 0.8,
    ) -> Series:
        """Bars from 0; `width` is on the x axis."""
        return self._add(Series("bars", name, _places(xs, ys), ys, color, width))

    def histogram(
        self, values: list[float], bins: int = 10, *, name: str = "", color: int = 0
    ) -> Series:
        """How many of the values are in each of so many equal parts of their range."""
        low = min(values) if values else 0.0
        high = max(values) if values else 1.0
        wide = (high - low) / float(bins) if high > low else 1.0
        counts = [0.0 for i in range(bins)]
        for v in values:
            counts[min(int((v - low) / wide), bins - 1)] += 1.0
        xs = [low + (float(i) + 0.5) * wide for i in range(bins)]
        return self.bars(counts, xs, name=name, color=color, width=wide * 0.95)

    def clear_series(self) -> None:
        self.series = []

    def color_of(self, s: Series) -> int:
        if s.color != 0:
            return s.color
        for i in range(len(self.series)):
            if self.series[i] is s:
                return COLORS[i % len(COLORS)]
        return COLORS[0]

    # ---- the view ----

    def fit(self) -> None:
        """Shows all, and follows the numbers again."""
        self.fits = True

    def _fitted(self) -> tuple[float, float, float, float]:
        some = False
        x0 = y0 = 0.0
        x1 = y1 = 1.0
        for s in self.series:
            if not s.visible:
                continue
            half = s.size * 0.5 if s.kind == "bars" else 0.0
            for i in range(min(len(s.xs), len(s.ys))):
                x = s.xs[i]
                y = s.ys[i]
                if not (math.isfinite(x) and math.isfinite(y)):
                    continue
                if not some:
                    some = True
                    x0 = x - half
                    x1 = x + half
                    y0 = y
                    y1 = y
                x0 = min(x0, x - half)
                x1 = max(x1, x + half)
                y0 = min(y0, y)
                y1 = max(y1, y)
                if half > 0.0:
                    y0 = min(y0, 0.0)
                    y1 = max(y1, 0.0)
        x0, x1 = apart(x0, x1)
        y0, y1 = apart(y0, y1)
        if self.axes:
            room = (y1 - y0) * 0.05
            y0 -= room
            y1 += room
        low = self.low
        high = self.high
        y0, y1 = apart(low if low is not None else y0, high if high is not None else y1)
        return x0, y0, x1, y1

    def _area(self, look: TextLook) -> tuple[float, float, float, float]:
        """Where the series are: x, y, width and height."""
        w, h = self.width, self.height
        if not self.axes:
            return 1.0, 1.0, max(w - 2.0, 1.0), max(h - 2.0, 1.0)
        x0, y0, x1, y1 = self.view
        step = tick_step(y1 - y0, h / 40.0)
        left = max(look.width(tick_text(y0, step)), look.width(tick_text(y1, step))) + 10.0
        bottom = look.size + 8.0
        return left, 6.0, max(w - left - 8.0, 1.0), max(h - bottom - 6.0, 1.0)

    def to_view(self, x: float, y: float) -> tuple[float, float]:
        """Where a point of the axes is in the control."""
        ax, ay, aw, ah = self._area(self.text_look("tick"))
        x0, y0, x1, y1 = self.view
        return ax + (x - x0) / (x1 - x0) * aw, ay + (y1 - y) / (y1 - y0) * ah

    def from_view(self, x: float, y: float) -> tuple[float, float]:
        """The point of the axes at a place in the control."""
        ax, ay, aw, ah = self._area(self.text_look("tick"))
        x0, y0, x1, y1 = self.view
        return x0 + (x - ax) / aw * (x1 - x0), y1 - (y - ay) / ah * (y1 - y0)

    def set_view(self, x0: float, y0: float, x1: float, y1: float) -> None:
        """Shows this part of the axes, until `fit`."""
        if not (x1 - x0 > 1.0e-12 and y1 - y0 > 1.0e-12):
            return
        if apart(x0, x1) != (x0, x1) or apart(y0, y1) != (y0, y1):
            return
        self.fits = False
        self.view = (x0, y0, x1, y1)
        on_view = self.on_view
        if on_view is not None:
            on_view()

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "click" and e.button == "left":
            for i in range(len(self._names)):
                x, y, w, h = self._names[i]
                if x <= e.x < x + w and y <= e.y < y + h:
                    named = [s for s in self.series if s.name]
                    if i < len(named):
                        named[i].visible = not named[i].visible
                    return True
            if self.moves and e.clicks == 2:
                self.fit()
            return self.moves
        if not self.moves:
            return False
        if e.kind == "down" and (e.button == "left" or e.button == "middle"):
            self._last_x = e.x
            self._last_y = e.y
            self._panning = True
            return True
        x0, y0, x1, y1 = self.view
        if e.kind == "drag" and self._panning:
            if not self.fits or abs(e.x - e.start_x) + abs(e.y - e.start_y) > 3.0:
                ax, ay, aw, ah = self._area(self.text_look("tick"))
                dx = (e.x - self._last_x) / aw * (x1 - x0)
                dy = (e.y - self._last_y) / ah * (y1 - y0)
                self.set_view(x0 - dx, y0 + dy, x1 - dx, y1 + dy)
                self._last_x = e.x
                self._last_y = e.y
            return True
        if e.kind == "wheel":
            by = math.pow(0.85, e.delta_y)
            fx = 1.0 if e.alt else by
            fy = 1.0 if e.shift else by
            px, py = self.from_view(e.x, e.y)
            self.set_view(
                px - (px - x0) * fx, py - (py - y0) * fy, px + (x1 - px) * fx, py + (y1 - py) * fy
            )
            return True
        if e.kind == "up" or e.kind == "cancel":
            self._panning = False
            return True
        return e.kind == "drag_start"

    # ---- drawing ----

    def content_size(self, width: float) -> tuple[float, float]:
        return (240.0, 160.0) if self.axes else (80.0, 24.0)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        if self.fits:
            self.view = self._fitted()
        look = self.text_look("tick")
        ax, ay, aw, ah = self._area(look)
        x0, y0, x1, y1 = self.view
        if self.axes:
            grid = self.style_color("background", 0x80808040, "grid")
            step = tick_step(x1 - x0, aw / 80.0)
            for v in ticks(x0, x1, step):
                x = ax + (v - x0) / (x1 - x0) * aw
                p.rect(x, ay, 1.0, ah, grid)
                text = tick_text(v, step)
                p.text_box(text, x - 40.0, ay + ah + 4.0, 80.0, look.size, look, "center")
            step = tick_step(y1 - y0, ah / 40.0)
            for v in ticks(y0, y1, step):
                y = ay + (y1 - v) / (y1 - y0) * ah
                p.rect(ax, y, aw, 1.0, grid)
                p.text_box(tick_text(v, step), 0.0, y - 8.0, ax - 6.0, 16.0, look, "right")
        p.clip(ax, ay, aw, ah)
        for s in self.series:
            if s.visible:
                self._draw_series(p, s, ax, ay, aw, ah)
        if self.axes and self.hovered and not self._panning:
            self._draw_near(p, look, ax, ay, aw, ah)
        p.unclip()
        self._names = []
        if self.legend and self.axes:
            self._draw_names(p, ax + aw, ay)

    def _draw_series(
        self, p: Painter, s: Series, ax: float, ay: float, aw: float, ah: float
    ) -> None:
        x0, y0, x1, y1 = self.view
        kx = aw / (x1 - x0)
        ky = ah / (y1 - y0)
        color = self.color_of(s)
        n = min(len(s.xs), len(s.ys))
        if s.kind == "bars":
            zero = ay + y1 * ky
            for i in range(n):
                left = ax + (s.xs[i] - s.size * 0.5 - x0) * kx
                wide = max(s.size * kx, 1.0)
                top = ay + (y1 - s.ys[i]) * ky
                if left + wide >= ax and left <= ax + aw and math.isfinite(top):
                    p.rect(left, min(top, zero), wide, abs(zero - top), color)
            return
        if s.kind == "points":
            for i in range(n):
                x = ax + (s.xs[i] - x0) * kx
                y = ay + (y1 - s.ys[i]) * ky
                if ax - s.size <= x <= ax + aw + s.size and ay - s.size <= y <= ay + ah + s.size:
                    p.circle(x, y, s.size, color)
            return
        # A line: of the points in one column of pixels, the first, the lowest, the highest and
        # the last. A number that is none breaks it.
        out: list[tuple[float, float]] = []
        far = 1.0e5  # (what is far outside is only cut off)
        column = 0
        held = 0  # of `out`, the points of this column
        before = False  # there is a point before this one
        was_x = was_y = 0.0
        for i in range(n):
            x = ax + (s.xs[i] - x0) * kx
            y = ay + (y1 - s.ys[i]) * ky
            if not (math.isfinite(x) and math.isfinite(y)):
                if len(out) > 1:
                    p.lines(out, s.size, color)
                out = []
                held = 0
                before = False
                continue
            near = abs(x) <= far and abs(y) <= far
            if before and not (near and abs(was_x) <= far and abs(was_y) <= far):
                cut = cut_line(was_x, was_y, x, y, far)
                if cut is not None:
                    if not out:
                        out.append((cut[0], cut[1]))
                    out.append((cut[2], cut[3]))
                if not near or cut is None:
                    if len(out) > 1:
                        p.lines(out, s.size, color)
                    out = []
                was_x = x
                was_y = y
                held = 1 if out else 0
                column = int(math.floor(x)) if near else 0
                continue
            before = True
            was_x = x
            was_y = y
            if not near:
                continue
            q = (x, y)
            c = int(math.floor(x))
            if held >= 4 and c == column:
                a, b, d = out[-3], out[-2], out[-1]
                low, high = (a, b) if a[1] <= b[1] else (b, a)
                if d[1] < low[1]:
                    low = d
                if d[1] > high[1]:
                    high = d
                first, second = (low, high) if low[0] <= high[0] else (high, low)
                out[-3] = first
                out[-2] = second
                out[-1] = q
            else:
                held = held + 1 if c == column and held > 0 else 1
                out.append(q)
            column = c
        if len(out) > 1:
            p.lines(out, s.size, color)

    def _draw_near(
        self, p: Painter, look: TextLook, ax: float, ay: float, aw: float, ah: float
    ) -> None:
        """The number that is nearest to the pointer."""
        at = ffi.new("fin_vec2 *")
        if lib.fin_pointer_at(self.id, 0, at) == 0:
            return
        mx: float = at.x
        my: float = at.y
        x0, y0, x1, y1 = self.view
        best = 24.0 * 24.0
        found: tuple[float, float, float, float] | None = None
        for s in self.series:
            if not s.visible:
                continue
            for i in range(min(len(s.xs), len(s.ys))):
                x = ax + (s.xs[i] - x0) / (x1 - x0) * aw
                y = ay + (y1 - s.ys[i]) / (y1 - y0) * ah
                d = (x - mx) * (x - mx) + (y - my) * (y - my)
                if d < best:
                    best = d
                    found = (x, y, s.xs[i], s.ys[i])
        if found is None:
            return
        x, y, vx, vy = found
        p.ring(x, y, 4.5, 1.5, self.text_look().color)
        text = f"{vx:.4g}, {vy:.4g}"
        w = look.width(text) + 12.0
        left = min(max(x + 8.0, ax), ax + aw - w)
        top = y - 26.0 if y - 26.0 >= ay else y + 8.0
        p.box(self, "legend", left, top, w, 20.0)
        p.text_box(text, left, top, w, 20.0, look, "center")

    def _draw_names(self, p: Painter, right: float, top: float) -> None:
        named = [s for s in self.series if s.name]
        if not named:
            return
        look = self.text_look("legend")
        line = look.size + 6.0
        w = 0.0
        for s in named:
            w = max(w, look.width(s.name))
        w += 34.0
        x = right - w - 6.0
        y = top + 6.0
        p.box(self, "legend", x, y, w, line * float(len(named)) + 6.0)
        y += 3.0
        for s in named:
            shown = TextLook(look.font, look.size, look.color if s.visible else look.color & ~0xA0)
            c = self.color_of(s)
            p.rect(x + 8.0, y + line * 0.5 - 4.0, 12.0, 8.0, c if s.visible else c & ~0xC0, 2.0)
            p.text_box(s.name, x + 26.0, y, w - 30.0, line, shown)
            self._names.append((x, y, w, line))
            y += line


def _places(xs: list[float] | None, ys: list[float]) -> list[float]:
    """The x of each y: its place, unless they are given."""
    return xs if xs is not None else [float(i) for i in range(len(ys))]
