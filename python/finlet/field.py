"""Text that the user types: TextInput, on one line or several, and fields for numbers:
NumberField, SpinBox, DragNumber, AngleField, and VectorField for several."""

import math
from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.app import after, animate, copy_text, end_hooks, hooks, now
from finlet.control import (
    HBox,
    Painter,
    TextLook,
    UIEvent,
    adopt,
    give_type,
    name_index,
    setup,
    style_name,
)
from finlet.widgets import EditSpan, snapped

BLINK: Final = 0.53
KINDS_OF_TEXT: Final = ("text", "multiline", "number", "email", "url", "password")
AXES: Final = ("X ", "Y ", "Z ", "W ")


def word_left(text: str, i: int) -> int:
    """Where Ctrl+Left goes from i: the start of the word before it."""
    while i > 0 and text[i - 1].isspace():
        i -= 1
    if i > 0 and not is_word(text[i - 1]):
        while i > 0 and not is_word(text[i - 1]) and not text[i - 1].isspace():
            i -= 1
        return i
    while i > 0 and is_word(text[i - 1]):
        i -= 1
    return i


def word_right(text: str, i: int) -> int:
    """... and Ctrl+Right: past the word and the spaces after it."""
    n = len(text)
    if i < n and is_word(text[i]):
        while i < n and is_word(text[i]):
            i += 1
    else:
        while i < n and not is_word(text[i]) and not text[i].isspace():
            i += 1
    while i < n and text[i].isspace():
        i += 1
    return i


def is_word(c: str) -> bool:
    return c.isalnum() or c == "_"


class Line:
    """A line as it is shown: its characters, from `begin` to `end`."""

    def __init__(self, begin: int, end: int) -> None:
        self.begin = begin
        self.end = end


class Snapshot:
    def __init__(self, text: str, caret: int, mark: int) -> None:
        self.text = text
        self.caret = caret
        self.mark = mark


class TextInput(EditSpan):
    """A field for text. `on_change` hears each change, `on_submit` Enter (Ctrl+Enter on several
    lines). It has the usual keys, the clipboard, undo, and input methods."""

    def __init__(
        self,
        text: str = "",
        *,
        placeholder: str = "",
        password: bool = False,
        multiline: bool = False,
        max_length: int = 0,
        kind: str = "text",
        on_change: Callable[[str], None] | None = None,
        on_submit: Callable[[str], None] | None = None,
    ) -> None:
        super().__init__("TextInput")
        self.placeholder = placeholder
        self.password = password
        self.multiline = multiline
        self.max_length = max_length
        self.kind = "password" if password else "multiline" if multiline else kind
        self.on_change = on_change
        self.on_submit = on_submit
        self.rows = 4  # of several lines: how high it wants to be
        self.columns = 12.0  # ... and wide, in text sizes
        self._text = text
        self._caret = len(text)
        self._mark = len(text)  # the other end of the selection
        self._scroll = 0.0
        self._goal = -1.0  # the x that Up and Down keep
        self._composing = ""
        self._composing_cursor = 0
        self._seen = 0.0  # when the caret last moved: it blinks from there
        self._undo: list[Snapshot] = []
        self._redo: list[Snapshot] = []
        self._run = ""  # what the last change was, to undo typing in one step
        self._words = False  # a double click selects by words
        self._lines: list[Line] = []
        self._lines_of = ""
        self._lines_width = -1.0
        setup(self.id, lib.FIN_CURSOR, 1.0)
        setup(self.id, lib.FIN_CLIPS, 1.0)

    # ---- the text ----

    @property
    def text(self) -> str:
        return self._text

    @text.setter
    def text(self, text: str) -> None:
        """The program's: it forgets the undo steps."""
        if text == self._text:
            return
        self._text = text
        self._caret = min(self._caret, len(text))
        self._mark = self._caret
        self._undo.clear()
        self._redo.clear()
        self._run = ""

    @property
    def caret(self) -> int:
        return self._caret

    @property
    def selection(self) -> tuple[int, int]:
        """Its first character and the one after it."""
        return min(self._caret, self._mark), max(self._caret, self._mark)

    @property
    def selected_text(self) -> str:
        a, b = self.selection
        return self._text[a:b]

    @property
    def composition(self) -> str:
        """What an input method is composing."""
        return self._composing

    def select(self, begin: int, end: int) -> None:
        self._mark = min(max(begin, 0), len(self._text))
        self._move(min(max(end, 0), len(self._text)), True)

    def select_all(self) -> None:
        self.select(0, len(self._text))

    def allowed(self, text: str) -> str:
        """What of typed or pasted text comes in."""
        if self.multiline:
            return text.replace("\r\n", "\n").replace("\r", "\n")
        return "".join([c for c in text.replace("\r\n", " ").replace("\n", " ") if c >= " "])

    def insert(self, text: str, run: str = "") -> None:
        """As the user types it: in place of the selection."""
        text = self.allowed(text)
        a, b = self.selection
        if self.max_length > 0:
            text = text[: max(0, self.max_length - (len(self._text) - (b - a)))]
        if text or a != b:
            self._change(self._text[:a] + text + self._text[b:], a + len(text), run)

    def _change(self, text: str, caret: int, run: str = "") -> None:
        self.begin_edit()
        if not run or run != self._run:
            self._undo.append(Snapshot(self._text, self._caret, self._mark))
            if len(self._undo) > 200:
                self._undo.pop(0)
        self._redo.clear()
        self._run = run
        self._show(text, caret, caret)

    def _show(self, text: str, caret: int, mark: int) -> None:
        self._text = text
        self._caret = caret
        self._mark = mark
        self._moved()
        self.changed()

    def changed(self) -> None:
        on_change = self.on_change
        if on_change is not None:
            on_change(self._text)

    def undo(self) -> bool:
        return self._step(self._undo, self._redo)

    def redo(self) -> bool:
        return self._step(self._redo, self._undo)

    def _step(self, back: list[Snapshot], forth: list[Snapshot]) -> bool:
        if not back:
            return False
        s = back.pop()
        forth.append(Snapshot(self._text, self._caret, self._mark))
        self._run = ""
        self.begin_edit()
        self._show(s.text, s.caret, s.mark)
        return True

    def submit(self) -> None:
        self.end_edit()
        on_submit = self.on_submit
        if on_submit is not None:
            on_submit(self._text)

    # ---- where things are ----

    def _shown(self) -> str:
        """The text as drawn: with what is being composed, and a password hidden."""
        text = self._text
        if self._composing:
            text = text[: self._caret] + self._composing + text[self._caret :]
        return "\u2022" * len(text) if self.password else text

    def lines(self, look: TextLook) -> list[Line]:
        text = self._shown()
        if not self.multiline:
            return [Line(0, len(text))]
        width = max(self.content_rect[2], 1.0)
        if text == self._lines_of and width == self._lines_width and self._lines:
            return self._lines
        data = text.encode()
        n: int = lib.fin_text_lines(look.font, look.size, data, width, ffi.NULL, 0)
        out = ffi.new("int[]", max(2 * n, 1))
        lib.fin_text_lines(look.font, look.size, data, width, out, 2 * n)
        lines: list[Line] = []
        at_byte = 0
        at = 0
        for i in range(n):
            b: int = out[2 * i]
            e: int = out[2 * i + 1]
            at += len(data[at_byte:b].decode())
            begin = at
            at += len(data[b:e].decode())
            at_byte = e
            lines.append(Line(begin, at))
        if not lines:
            lines.append(Line(0, 0))
        self._lines = lines
        self._lines_of = text
        self._lines_width = width
        return lines

    def _line_of(self, lines: list[Line], i: int) -> int:
        found = 0
        for k in range(len(lines)):
            if lines[k].begin <= i:
                found = k
        return found

    def _place(self, i: int, look: TextLook) -> tuple[float, float]:
        """Where the caret is before a shown character, from the content's corner, unscrolled."""
        lines = self.lines(look)
        k = self._line_of(lines, i)
        text = self._shown()
        return look.width(text[lines[k].begin : min(i, lines[k].end)]), float(k) * look.size * 1.25

    def _index_at(self, x: float, y: float) -> int:
        """The character boundary nearest to a point of the control."""
        look = self.text_look()
        cx, cy, cw, ch = self.content_rect
        lines = self.lines(look)
        k = 0
        if self.multiline:
            y += self._scroll
            k = min(max(int((y - cy) // (look.size * 1.25)), 0), len(lines) - 1)
        else:
            x += self._scroll
        line = self._shown()[lines[k].begin : lines[k].end]
        data = line.encode()
        b: int = lib.fin_text_offset(look.font, look.size, data, max(x - cx, 0.0))
        return min(lines[k].begin + len(data[:b].decode()), len(self._text))

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        size = look.size
        if self.multiline:
            return size * self.columns, size * 1.25 * float(self.rows)
        return size * self.columns, look.line_height

    # ---- moving ----

    def _move(self, to: int, keep: bool) -> None:
        self._caret = to
        if not keep:
            self._mark = to
        self._run = ""
        self._moved()

    def _moved(self) -> None:
        self._seen = now()
        self._goal = -1.0

    def _vertical(self, by: int, keep: bool) -> None:
        look = self.text_look()
        lines = self.lines(look)
        x, _ = self._place(self._caret, look)
        if self._goal >= 0.0:
            x = self._goal
        k = self._line_of(lines, self._caret) + by
        if k < 0:
            to = 0
        elif k >= len(lines):
            to = len(self._text)
        else:
            data = self._text[lines[k].begin : lines[k].end].encode()
            b: int = lib.fin_text_offset(look.font, look.size, data, x)
            to = lines[k].begin + len(data[:b].decode())
        self._move(to, keep)
        self._goal = x

    def _erase(self, to: int, run: str) -> None:
        if self._caret != self._mark:
            self.insert("")
            return
        a, b = min(self._caret, to), max(self._caret, to)
        if a != b:
            self._change(self._text[:a] + self._text[b:], a, run)

    def _key(self, e: UIEvent) -> bool:
        text, caret = self._text, self._caret
        key = e.key
        keep = e.shift
        if self._composing:
            return key in (
                "left",
                "right",
                "up",
                "down",
                "home",
                "end",
                "backspace",
                "delete",
                "enter",
            )
        if key == "left" or key == "right":
            a, b = self.selection
            if e.primary:
                self._move(
                    word_left(text, caret) if key == "left" else word_right(text, caret), keep
                )
            elif a != b and not keep:
                self._move(a if key == "left" else b, False)
            else:
                self._move(max(caret - 1, 0) if key == "left" else min(caret + 1, len(text)), keep)
            return True
        if key == "home" or key == "end":
            line = Line(0, len(text))
            if not e.primary:
                lines = self.lines(self.text_look())
                line = lines[self._line_of(lines, caret)]
            self._move(line.begin if key == "home" else line.end, keep)
            return True
        if self.multiline and key in ("up", "down", "page_up", "page_down"):
            page = max(int(self.content_rect[3] / (self.text_look().size * 1.25)) - 1, 1)
            by = 1 if key in ("up", "down") else page
            self._vertical(-by if key in ("up", "page_up") else by, keep)
            return True
        if key == "backspace":
            self._erase(word_left(text, caret) if e.primary else max(caret - 1, 0), "erase")
            return True
        if key == "delete":
            if keep and caret != self._mark:
                self.cut()
            else:
                self._erase(
                    word_right(text, caret) if e.primary else min(caret + 1, len(text)), "delete"
                )
            return True
        if key == "enter":
            if self.multiline and not e.primary:
                self.insert("\n")
            else:
                self.submit()
            return True
        if e.primary and not e.alt:
            c = e.character.lower()
            if c == "a":
                self.select_all()
            elif c == "c":
                self.copy()
            elif c == "x":
                self.cut()
            elif c == "v":
                lib.fin_paste(self.id)
            elif c == "z" and not keep:
                self.undo()
            elif c == "y" or (c == "z" and keep):
                self.redo()
            else:
                return False
            return True
        # (A key that types: its text comes by itself; no shortcut takes it.)
        return (
            bool(e.character) and not e.primary and not e.alt and key != "tab" and key != "escape"
        )

    def copy(self) -> None:
        if self._caret != self._mark and not self.password:
            copy_text(self.selected_text)

    def cut(self) -> None:
        if self._caret != self._mark and not self.password:
            copy_text(self.selected_text)
            self.insert("")

    def _take_composition(self) -> None:
        """What an input method composes becomes text, when the user goes on elsewhere: as the
        fields of Windows do. The input method is told to forget it."""
        text = self._composing
        if text:
            self._composing = ""
            lib.fin_text_input_end(self.id)
            self.insert(text)

    def ui_event(self, e: UIEvent) -> bool:
        kind = e.kind
        if kind == "down":
            if e.button != "left":
                return False
            self._take_composition()
            i = self._index_at(e.x, e.y)
            self._words = e.clicks == 2
            if e.clicks == 2:
                a = word_left(self._text, min(i + 1, len(self._text)))
                b = a
                while b < len(self._text) and is_word(self._text[b]):
                    b += 1
                self.select(a, max(b, min(a + 1, len(self._text))))
            elif e.clicks > 2:
                self.select_all()
            else:
                self._move(i, e.shift)
            return True
        if kind == "drag" and e.button == "left":
            if e.clicks < 2:
                self._move(self._index_at(e.x, e.y), True)
            return True
        if kind == "up" or kind == "click" or kind == "drag_start":
            return e.button == "left"
        if kind == "wheel" and self.multiline:
            before = self._scroll
            self._scroll_to(self._scroll - e.delta_y * 40.0)
            self._seen = -1.0e9  # (not back to the caret)
            return self._scroll != before
        if kind == "focus":
            self._seen = now()
            return True
        if kind == "blur":
            self._take_composition()
            self.end_edit()
            lib.fin_text_input_end(self.id)
            return True
        if kind == "text":
            self._composing = ""
            self.insert(e.text, "" if len(e.text) > 1 or e.text.isspace() else "type")
            return True
        if kind == "composition":
            if e.text and self._caret != self._mark:
                self.insert("")
            self._composing = e.text
            self._composing_cursor = min(max(e.cursor, 0), len(e.text))
            self._seen = now()
            return True
        if kind == "key":
            return self._key(e)
        if kind == "dismiss" and self._composing:
            return True
        return False

    # ---- drawing ----

    def _scroll_to(self, v: float) -> None:
        look = self.text_look()
        x0, y0, w, h = self.content_rect
        if self.multiline:
            room = float(len(self.lines(look))) * look.size * 1.25 - h
        else:
            room = look.width(self._shown()) + 2.0 - w
        self._scroll = max(0.0, min(v, room))

    def _follow(self, look: TextLook, x: float, y: float) -> None:
        """Scrolls so that the caret shows."""
        x0, y0, w, h = self.content_rect
        at = y if self.multiline else x
        room = h - look.size * 1.25 if self.multiline else w - 2.0
        if self._seen > -1.0e8:
            self._scroll = max(min(self._scroll, at), at - room)
        self._scroll_to(self._scroll)

    def draw(self, p: Painter) -> None:
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        look = self.text_look()
        x, y, cw, ch = self.content_rect
        step = look.size * 1.25
        text = self._shown()
        focused = self.focused
        lines = self.lines(look)
        shown_caret = self._caret + (self._composing_cursor if self._composing else 0)
        caret_x, caret_y = self._place(shown_caret, look)
        if focused:
            self._follow(look, caret_x, caret_y)
        left = x if self.multiline else x - self._scroll
        top = y - self._scroll if self.multiline else y + (ch - look.size) * 0.5
        p.clip(x - 1.0, y - 2.0, cw + 2.0, ch + 4.0)
        if not text and self.placeholder:
            p.text(self.placeholder, x, top + look.baseline, self.text_look("placeholder"))
        a, b = self.selection
        for k in range(len(lines)):
            line_y = top + float(k) * step
            if line_y > y + ch or line_y + step < y:
                continue
            line = lines[k]
            words = text[line.begin : line.end]
            if focused and a != b and a <= line.end and b >= line.begin and not self._composing:
                x0 = look.width(words[: max(a - line.begin, 0)])
                x1 = look.width(words[: max(b - line.begin, 0)])
                if b > line.end:
                    x1 += look.size * 0.3
                p.rect(
                    left + x0,
                    line_y - 2.0,
                    x1 - x0,
                    look.size + 4.0,
                    self.style_color("background", 0, "selection"),
                )
            p.text(words, left, line_y + look.baseline, look)
            if self._composing:
                u0 = max(self._caret - line.begin, 0)
                u1 = min(self._caret + len(self._composing), line.end) - line.begin
                if u1 > u0:
                    under = line_y + look.size + 1.0
                    p.rect(
                        left + look.width(words[:u0]),
                        under,
                        look.width(words[u0:u1]),
                        1.0,
                        look.color,
                    )
        if focused:
            time = now()
            seen = self._seen if self._seen > 0.0 else 0.0
            if int((time - seen) / BLINK) % 2 == 0:
                c = self.style_color("border_color", look.color, "caret")
                p.rect(left + caret_x, top + caret_y - 1.0, 1.5, look.size + 2.0, c)
            blink(BLINK - (time - seen) % BLINK)
            n = name_index(KINDS_OF_TEXT, self.kind, "kind")
            lib.fin_text_input(self.id, n, left + caret_x, top + caret_y, 1.0, look.size)
        p.unclip()


_blinks: list[float] = []


def blink(seconds: float) -> None:
    """One more frame after that time, for the caret (one is enough, however many ask)."""
    time = now()
    if _blinks and _blinks[0] > time:
        return
    _blinks.clear()
    _blinks.append(time + seconds)
    after(seconds, animate)


class NumberField(TextInput):
    """A number to type, or to step with the arrow keys. `digits` after the point."""

    def __init__(
        self,
        value: float = 0.0,
        min: float = -1.0e15,
        max: float = 1.0e15,
        step: float = 1.0,
        digits: int = 0,
        on_value: Callable[[float], None] | None = None,
    ) -> None:
        super().__init__(number_text(value, digits), kind="number")
        self.min = min
        self.max = max
        self.step = step
        self.digits = digits
        self.on_value = on_value
        self.columns = 4.0
        self._value = value

    @property
    def value(self) -> float:
        return self._value

    @value.setter
    def value(self, value: float) -> None:
        self._value = value
        if not self.focused or not self.editing:
            self.text = number_text(value, self.digits)

    def allowed(self, text: str) -> str:
        return "".join([c for c in text if c in "0123456789+-.eE"])

    def choose(self, value: float) -> None:
        """As the user does it."""
        v = min(max(value, self.min), self.max)
        if v != self._value:
            self._value = v
            on_value = self.on_value
            if on_value is not None:
                on_value(v)

    def read(self) -> bool:
        """The number that is typed; whether it is one."""
        try:
            v = float(self.text)
        except ValueError:
            return False
        if v != v or v < self.min or v > self.max:
            return False
        self.choose(v)
        return True

    def changed(self) -> None:
        self.set_state("invalid", not self.read())

    def step_by(self, n: float) -> None:
        self.begin_edit()
        self.choose(snapped(self._value + n * self.step, self.min, self.max, 0.0))
        self._write()

    def _write(self) -> None:
        self.text = number_text(self._value, self.digits)
        self.set_state("invalid", False)
        self.select_all()

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "key" and e.key in ("up", "down"):
            self.step_by((1.0 if e.key == "up" else -1.0) * (10.0 if e.shift else 1.0))
            return True
        if e.kind == "blur":
            taken = super().ui_event(e)
            self._write()
            return taken
        if e.kind == "focus":
            self.select_all()
        return super().ui_event(e)

    def submit(self) -> None:
        self._write()
        super().submit()


def number_text(value: float, digits: int) -> str:
    if digits <= 0:
        return str(int(round(value)))
    return f"{value:.{digits}f}"


class SpinBox(NumberField):
    """A NumberField with buttons for more and less, that repeat while they are held."""

    def __init__(
        self,
        value: float = 0.0,
        min: float = 0.0,
        max: float = 100.0,
        step: float = 1.0,
        digits: int = 0,
        on_value: Callable[[float], None] | None = None,
    ) -> None:
        super().__init__(value, min, max, step, digits, on_value)
        self._side = 0.0  # the button that is held: -1 or 1
        self._next = 0.0
        give_type(self.id, "SpinBox")
        lib.fin_style_set_sides(self.id, style_name("padding"), 8.0, 6.0, 44.0, 6.0)

    def repeat(self) -> bool:
        """Before a frame, while a button may be held: the next step when it is due. False: it is
        not held any more."""
        if self._side == 0.0 or not self.alive:
            return False
        if now() >= self._next:
            self._next = now() + self.style_number("repeat_interval", 0.06)
            self.step_by(self._side)
        animate()
        return True

    def _button(self, x: float) -> float:
        w = self.width
        return 1.0 if x >= w - 20.0 else -1.0 if x >= w - 40.0 else 0.0

    def ui_event(self, e: UIEvent) -> bool:
        if e.kind == "down" and e.button == "left":
            side = self._button(e.x)
            if side != 0.0:
                self._side = side
                if self not in _held:
                    _held.append(self)
                self._next = now() + self.style_number("repeat_delay", 0.4)
                self.step_by(side)
                animate()
                return True
        if self._side != 0.0 and e.kind in ("drag", "drag_start", "up", "cancel", "click"):
            if e.kind != "drag" and e.kind != "drag_start":
                self._side = 0.0
                self.end_edit()
            return True
        return super().ui_event(e)

    def draw(self, p: Painter) -> None:
        super().draw(p)
        w, h = self.width, self.height
        c = self.style_color("border_color", 0xFFFFFFFF, "sign")
        for side in (-1.0, 1.0):
            x = w - 20.0 if side > 0.0 else w - 40.0
            p.box(self, "button", x + 1.0, 3.0, 17.0, h - 6.0)
            mx = x + 9.5
            my = h * 0.5
            p.rect(mx - 4.0, my - 0.75, 8.0, 1.5, c)
            if side > 0.0:
                p.rect(mx - 0.75, my - 4.0, 1.5, 8.0, c)


_held: list[SpinBox] = []


def repeat_held() -> None:
    """(Not in `draw`: what hears the steps may change the controls.)"""
    for box in list(_held):
        if not box.repeat() and box in _held:
            _held.remove(box)


hooks.append(repeat_held)


def _forget_held() -> None:
    _held.clear()


end_hooks.append(_forget_held)


# ---- numbers that a drag changes ----


class DragNumber(NumberField):
    """A number to drag sideways: `speed` for each pixel, ten times that with Shift, a tenth with
    Alt. A click, or Enter, lets the user type it instead."""

    def __init__(
        self,
        value: float = 0.0,
        min: float = -1.0e15,
        max: float = 1.0e15,
        speed: float = 1.0,
        digits: int = 0,
        on_value: Callable[[float], None] | None = None,
        *,
        prefix: str = "",
        suffix: str = "",
    ) -> None:
        super().__init__(value, min, max, speed, digits, on_value)
        self.prefix = prefix
        self.suffix = suffix
        self.typing = False
        self._from = 0.0  # the value when the drag began, and where that was
        self._from_x = 0.0
        self._dragged = False
        give_type(self.id, "DragNumber")
        setup(self.id, lib.FIN_CURSOR, 8.0)

    @property
    def shown_text(self) -> str:
        """The value, with what goes before and after it."""
        return self.prefix + number_text(self.value, self.digits) + self.suffix

    def content_size(self, width: float) -> tuple[float, float]:
        look = self.text_look()
        return max(look.width(self.shown_text), look.size * 3.0), look.line_height

    def start_typing(self) -> None:
        if not self.typing:
            self.typing = True
            self.set_cursor("text")
            self.text = number_text(self.value, self.digits)
            self.grab_focus()
            self.select_all()

    def _stop_typing(self) -> None:
        if self.typing:
            self.typing = False
            self.set_cursor("resize_ew")

    def submit(self) -> None:
        super().submit()
        self._stop_typing()

    def ui_event(self, e: UIEvent) -> bool:
        kind = e.kind
        if kind == "blur":
            taken = super().ui_event(e)
            self._stop_typing()
            return taken
        if self.typing:
            if kind == "dismiss" and not self.composition:
                self.submit()
                return True
            return super().ui_event(e)
        if kind == "down":
            if e.button != "left":
                return False
            self._from = self.value
            self._from_x = e.x
            self._dragged = False
            return True
        if kind == "drag" and e.button == "left":
            by = e.x - self._from_x
            if self._dragged or abs(by) >= 3.0:
                self._dragged = True
                self.begin_edit()
                fast = 10.0 if e.shift else 0.1 if e.alt else 1.0
                # (From here on: another speed does not jump.)
                self._from += by * self.step * fast
                self._from = min(max(self._from, self.min), self.max)
                self._from_x = e.x
                self.choose(float(number_text(self._from, self.digits)))
                self.text = number_text(self.value, self.digits)
            return True
        if kind == "up" or kind == "cancel":
            self.end_edit()
            return True
        if kind == "click":
            if e.button == "left" and not self._dragged:
                self.start_typing()
            return e.button == "left"
        if kind == "confirm" or (kind == "key" and e.key == "enter"):
            self.start_typing()
            return True
        if kind == "text":
            self.start_typing()
            return super().ui_event(e)
        if kind == "key" and e.key not in ("up", "down"):
            return False
        if kind == "key_up":
            self.end_edit()
            return False
        if kind == "drag_start":
            return True
        return super().ui_event(e)

    def draw(self, p: Painter) -> None:
        if self.typing:
            super().draw(p)
            return
        w, h = self.width, self.height
        p.box(self, "", 0.0, 0.0, w, h)
        x, y, cw, ch = self.content_rect
        p.text_box(self.shown_text, x, y, cw, ch, self.text_look(), "center", overflow="ellipsis")


class AngleField(DragNumber):
    """An angle: kept in radians (`angle`), shown and dragged in degrees."""

    def __init__(self, angle: float = 0.0, on_angle: Callable[[float], None] | None = None) -> None:
        super().__init__(math.degrees(angle), speed=1.0, digits=1, suffix="°")
        self.on_angle = on_angle

    @property
    def angle(self) -> float:
        return math.radians(self.value)

    @angle.setter
    def angle(self, angle: float) -> None:
        self.value = math.degrees(angle)

    def choose(self, value: float) -> None:
        before = self.value
        super().choose(value)
        on_angle = self.on_angle
        if on_angle is not None and self.value != before:
            on_angle(self.angle)


class VectorField(HBox):
    """Several numbers in a row, such as a place: DragNumbers, up to four of them named."""

    def __init__(
        self,
        values: list[float],
        on_change: Callable[[list[float]], None] | None = None,
        *,
        min: float = -1.0e15,
        max: float = 1.0e15,
        speed: float = 0.1,
        digits: int = 2,
    ) -> None:
        super().__init__(gap=4.0)
        self.on_change = on_change
        self.fields: list[DragNumber] = []
        for i in range(len(values)):
            name = AXES[i] if len(values) <= len(AXES) else ""
            f = DragNumber(values[i], min, max, speed, digits, prefix=name)
            f.options(grow=1.0, basis=0.0)
            self.fields.append(f)
            adopt(self.id, self.children, f)
        for f in self.fields:
            f.on_value = self._changed

    @property
    def values(self) -> list[float]:
        return [f.value for f in self.fields]

    @values.setter
    def values(self, values: list[float]) -> None:
        for i in range(len(self.fields)):
            if self.fields[i].value != values[i]:
                self.fields[i].value = values[i]

    def _changed(self, value: float) -> None:
        on_change = self.on_change
        if on_change is not None:
            on_change(self.values)
