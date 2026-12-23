"""Widgets by calls instead of objects: for tools and settings that are quick to write.

    def tools(im: ui.Immediate) -> None:
        with im.panel("Brush", 10.0, 10.0):
            state.size = im.slider("Size", state.size, 1.0, 100.0)
            if im.button("Clear"):
                state.clear()

    ui.Immediate(app.root, tools)

The function runs before each frame. A call makes its widget the first time, finds it again the
next (by its kind, its text and where it is; `id` tells two alike apart) and destroys it when it is
not called any more.
"""

from collections.abc import Callable
from typing import Self

from finlet.app import FrameCall, animate, before_frames
from finlet.control import Control, HBox, Painter, Panel, VBox, give_type
from finlet.field import SpinBox, TextInput
from finlet.widgets import (
    Button,
    Checkbox,
    Label,
    ProgressBar,
    Separator,
    Slider,
    Toggle,
    draw_choice,
)


class Slot:
    """A widget of a place in the function, and the ones called inside it."""

    def __init__(self, control: Control) -> None:
        self.control = control
        self.frame = 0
        self.slots: dict[str, Slot] = {}
        self.used = 0  # how many widgets this frame has put in it
        self.changed = False  # by the user, since the last frame


class Scope:
    """`with im.panel(...)`: what is called inside goes into it."""

    def __init__(self, im: "Immediate", slot: Slot) -> None:
        self.im = im
        self.slot = slot

    def __enter__(self) -> Self:
        self.im.stack.append(self.slot)
        return self

    def __exit__(self, kind: object, error: object, trace: object) -> None:
        self.im.stack.pop()


class Immediate:
    """Runs a function that says what a control shows, each frame, until `stop`."""

    def __init__(self, root: Control, show: "Callable[[Immediate], None]") -> None:
        self.root = Slot(root)
        self.show = show
        self.stack: list[Slot] = []
        self.frame = 0
        self.again = False
        self.call: FrameCall | None = None
        self.call = before_frames(self.run)

    def stop(self) -> None:
        """Ends it, and the widgets it made."""
        self._forget()
        self.frame += 1
        self._sweep(self.root)

    def run(self) -> None:
        if not self.root.control.alive:
            self._forget()
            return
        self.frame += 1
        self.again = False
        self.root.used = 0
        self.stack = [self.root]
        self.show(self)
        self._sweep(self.root)
        if self.again:  # what was said before the change is said anew
            animate()

    def _forget(self) -> None:
        call = self.call
        if call is not None:
            call.stop()
            self.call = None

    def _sweep(self, slot: Slot) -> None:
        for key in list(slot.slots):
            s = slot.slots[key]
            if s.frame != self.frame:
                s.control.destroy()
                slot.slots.pop(key)
            else:
                self._sweep(s)

    def _find(self, kind: str, text: str, id: str, make: Callable[[], Control]) -> Slot:
        at = self.stack[-1]
        key = f"{kind}\n{id if id else text}"
        first = key
        n = 1
        while key in at.slots and at.slots[key].frame == self.frame:  # a second one alike
            n += 1
            key = f"{first}\n{n}"
        old = at.slots.get(key)
        if old is not None and old.control.alive:
            found: Slot = old
            here = at.control.children
            i = self._place(at)
            if i >= len(here) or here[i] is not found.control:
                at.control.add_child(found.control, i)
        else:
            found = Slot(make())
            at.slots[key] = found
            at.control.add_child(found.control, self._place(at))
        found.frame = self.frame
        found.used = 0
        at.used += 1
        return found

    def _place(self, at: Slot) -> int:
        """Where the next widget goes: after the ones so far, and what the program put there."""
        first = len(at.control.children) - len(at.slots) if at is self.root else 0
        return max(first, 0) + at.used

    def _touch(self, s: Slot) -> bool:
        """Whether the user changed it since the last frame."""
        changed = s.changed
        s.changed = False
        if changed:
            self.again = True
        return changed

    # ---- containers ----

    def panel(
        self, title: str = "", x: float = 10.0, y: float = 10.0, *, width: float = 0.0, id: str = ""
    ) -> Scope:
        s = self._find("panel", title, id, Panel)
        s.control.options(x=x, y=y, min_width=width, padding=10.0)
        self.stack.append(s)
        column = self._find("column", "", "", _column)
        self.stack.pop()
        scope = Scope(self, column)
        if title:
            self.stack.append(column)
            self.label(title)
            self.stack.pop()
        return scope

    def row(self, *, id: str = "") -> Scope:
        return Scope(self, self._find("row", "", id, _row))

    def column(self, *, id: str = "") -> Scope:
        return Scope(self, self._find("column", "", id, _column))

    def _labelled(self, kind: str, text: str, id: str, make: Callable[[], Control]) -> Slot:
        row = self._find("row " + kind, text, id, _row)
        self.stack.append(row)
        self.label(text, id="label").options(min_width=80.0)
        s = self._find(kind, "", "", make)
        self.stack.pop()
        return s

    # ---- widgets ----

    def label(self, text: str, *, id: str = "") -> Label:
        s = self._find("label", "", id, Label)
        c = s.control
        if not isinstance(c, Label):
            raise TypeError("not a label")
        c.text = text
        return c

    def separator(self) -> None:
        self._find("separator", "", "", Separator)

    def button(self, text: str, *, id: str = "", disabled: bool = False) -> bool:
        """True in the frame after it was pressed."""
        s = self._find("button", text, id, Button)
        c = s.control
        if isinstance(c, Button):
            c.text = text
            c.disabled = disabled
            c.on_press = _marker(s)
        return self._touch(s)

    def checkbox(self, text: str, value: bool, *, id: str = "") -> bool:
        s = self._find("checkbox", text, id, Checkbox)
        c = s.control
        if isinstance(c, Checkbox):
            c.text = text
            c.on_edit_end = _marker(s)
            if self._touch(s):
                return c.checked
            c.checked = value
        return value

    def toggle(self, text: str, value: bool, *, id: str = "") -> bool:
        s = self._find("toggle", text, id, Toggle)
        c = s.control
        if isinstance(c, Toggle):
            c.text = text
            c.on_edit_end = _marker(s)
            if self._touch(s):
                return c.checked
            c.checked = value
        return value

    def radio(self, text: str, value: str, current: str, *, id: str = "") -> str:
        """One of several: self.mode = im.radio("Easy", "easy", self.mode)."""
        s = self._find("radio", text, id, _Choice)
        c = s.control
        if isinstance(c, _Choice):
            c.text = text
            c.on_edit_end = _marker(s)
            chosen = self._touch(s)
            c.checked = chosen or value == current
            if chosen:
                return value
        return current

    def slider(
        self,
        text: str,
        value: float,
        min: float = 0.0,
        max: float = 1.0,
        *,
        step: float = 0.0,
        id: str = "",
    ) -> float:
        s = self._labelled("slider", text, id, _slider)
        c = s.control
        if isinstance(c, Slider):
            c.min = min
            c.max = max
            c.step = step
            c.on_change = _float_marker(s)
            if self._touch(s):
                return c.value
            c.value = value
        return value

    def spinbox(
        self,
        text: str,
        value: float,
        min: float = 0.0,
        max: float = 100.0,
        step: float = 1.0,
        *,
        digits: int = 0,
        id: str = "",
    ) -> float:
        s = self._labelled("spinbox", text, id, SpinBox)
        c = s.control
        if isinstance(c, SpinBox):
            c.min = min
            c.max = max
            c.step = step
            c.digits = digits
            c.on_value = _float_marker(s)
            if self._touch(s):
                return c.value
            if c.value != value:
                c.value = value
        return value

    def text_input(self, text: str, value: str, *, placeholder: str = "", id: str = "") -> str:
        s = self._labelled("text", text, id, _text)
        c = s.control
        if isinstance(c, TextInput):
            c.placeholder = placeholder
            c.on_change = _str_marker(s)
            if self._touch(s):
                return c.text
            c.text = value
        return value

    def progress(self, fraction: float, *, text: str = "", id: str = "") -> None:
        s = (
            self._labelled("progress", text, id, _progress)
            if text
            else self._find("progress", "", id, ProgressBar)
        )
        c = s.control
        if isinstance(c, ProgressBar):
            c.value = fraction


class _Choice(Checkbox):
    """A radio button without a group: the calls keep the choice."""

    def __init__(self) -> None:
        super().__init__()
        give_type(self.id, "RadioButton")

    def draw_mark(self, p: Painter, x: float, y: float, box: float) -> None:
        draw_choice(self, p, x, y, box, self.checked)


def _row() -> Control:
    return HBox(gap=6.0, align="center")


def _column() -> Control:
    return VBox(gap=6.0).options(anchor="full")


def _slider() -> Control:
    return Slider().options(grow=1.0, min_width=120.0)


def _text() -> Control:
    return TextInput().options(grow=1.0)


def _progress() -> Control:
    return ProgressBar().options(grow=1.0)


def _marker(s: Slot) -> Callable[[], None]:
    def mark() -> None:
        s.changed = True

    return mark


def _float_marker(s: Slot) -> Callable[[float], None]:
    def mark(value: float) -> None:
        s.changed = True

    return mark


def _str_marker(s: Slot) -> Callable[[str], None]:
    def mark(value: str) -> None:
        s.changed = True

    return mark
