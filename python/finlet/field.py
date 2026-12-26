"""Text that the user types: TextInput, on one line or several, and fields for numbers:
NumberField, SpinBox, DragNumber, AngleField, and VectorField for several."""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.control import (
    CALL_USUAL,
    HBox,
    adopt,
    controls,
    get_flag,
    get_number,
    get_text,
    no_calls,
    put_number,
    put_text,
)
from finlet.widgets import EditSpan

AXES: Final = ("X ", "Y ", "Z ", "W ")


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
        widget: str = "TextInput",
    ) -> None:
        super().__init__("", CALL_USUAL, widget)
        self.on_change = on_change
        self.on_submit = on_submit
        if text:
            put_text(self.id, "text", text)
            end = len(text)
            lib.fin_field_select(self.id, end, end)
        if placeholder:
            put_text(self.id, "placeholder", placeholder)
        if password:
            put_number(self.id, "password", 1.0)
        if multiline:
            put_number(self.id, "multiline", 1.0)
        if max_length:
            put_number(self.id, "max_length", float(max_length))
        if kind != "text":
            put_text(self.id, "kind", kind)
        if type(self) is TextInput:
            no_calls(self.id)

    @property
    def text(self) -> str:
        return get_text(self.id, "text")

    @text.setter
    def text(self, text: str) -> None:
        """The program's: it forgets the undo steps."""
        put_text(self.id, "text", text)

    @property
    def placeholder(self) -> str:
        return get_text(self.id, "placeholder")

    @placeholder.setter
    def placeholder(self, value: str) -> None:
        put_text(self.id, "placeholder", value)

    @property
    def password(self) -> bool:
        return get_flag(self.id, "password")

    @password.setter
    def password(self, value: bool) -> None:
        put_number(self.id, "password", 1.0 if value else 0.0)

    @property
    def multiline(self) -> bool:
        return get_flag(self.id, "multiline")

    @multiline.setter
    def multiline(self, value: bool) -> None:
        put_number(self.id, "multiline", 1.0 if value else 0.0)

    @property
    def max_length(self) -> int:
        """In characters; 0: any."""
        return int(get_number(self.id, "max_length"))

    @max_length.setter
    def max_length(self, value: int) -> None:
        put_number(self.id, "max_length", float(value))

    @property
    def kind(self) -> str:
        """What a keyboard on a screen is for: "text", "number", "email" or "url"."""
        return get_text(self.id, "kind")

    @kind.setter
    def kind(self, value: str) -> None:
        put_text(self.id, "kind", value)

    @property
    def rows(self) -> int:
        """Of several lines: how high it wants to be."""
        return int(get_number(self.id, "rows"))

    @rows.setter
    def rows(self, value: int) -> None:
        put_number(self.id, "rows", float(value))

    @property
    def columns(self) -> float:
        """How wide it wants to be, in text sizes."""
        return get_number(self.id, "columns")

    @columns.setter
    def columns(self, value: float) -> None:
        put_number(self.id, "columns", value)

    @property
    def caret(self) -> int:
        n: int = lib.fin_field_get(self.id, lib.FIN_FIELD_CARET)
        return n

    @property
    def selection(self) -> tuple[int, int]:
        """Its first character and the one after it."""
        a: int = lib.fin_field_get(self.id, lib.FIN_FIELD_BEGIN)
        b: int = lib.fin_field_get(self.id, lib.FIN_FIELD_END)
        return a, b

    @property
    def selected_text(self) -> str:
        return ffi.string(lib.fin_field_text(self.id, lib.FIN_FIELD_SELECTED)).decode()

    @property
    def composition(self) -> str:
        """What an input method is composing."""
        return ffi.string(lib.fin_field_text(self.id, lib.FIN_FIELD_COMPOSITION)).decode()

    def select(self, begin: int, end: int) -> None:
        lib.fin_field_select(self.id, max(begin, 0), max(end, 0))

    def select_all(self) -> None:
        self.select(0, len(self.text))

    def insert(self, text: str) -> None:
        """As the user types it: in place of the selection."""
        controls[self.id] = self
        lib.fin_field_insert(self.id, text.encode())

    def undo(self) -> bool:
        return self.act("undo", 0.0)

    def redo(self) -> bool:
        return self.act("redo", 0.0)

    def copy(self) -> None:
        self.act("copy", 0.0)

    def cut(self) -> None:
        self.act("cut", 0.0)

    def submit(self) -> None:
        """As the user does it."""
        self.act("submit", 0.0)

    def changed(self) -> None:
        """The user changed the text. (For a class made from this one, as `submitted` is.)"""
        on_change = self.on_change
        if on_change is not None:
            on_change(self.text)

    def submitted(self) -> None:
        """The user entered the text."""
        on_submit = self.on_submit
        if on_submit is not None:
            on_submit(self.text)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_CHANGE:
            self.changed()
        elif what == lib.FIN_TOLD_SUBMIT:
            self.submitted()
        else:
            super().told(what, a, b, text)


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
        *,
        widget: str = "NumberField",
    ) -> None:
        super().__init__(widget=widget)
        self.on_value = on_value
        give_range(self.id, value, min, max, step, digits)
        if type(self) is NumberField:
            no_calls(self.id)

    @property
    def value(self) -> float:
        return get_number(self.id, "value")

    @value.setter
    def value(self, value: float) -> None:
        """(While the user types another one, the text stays.)"""
        put_number(self.id, "value", value)

    @property
    def min(self) -> float:
        return get_number(self.id, "min")

    @min.setter
    def min(self, value: float) -> None:
        put_number(self.id, "min", value)

    @property
    def max(self) -> float:
        return get_number(self.id, "max")

    @max.setter
    def max(self, value: float) -> None:
        put_number(self.id, "max", value)

    @property
    def step(self) -> float:
        return get_number(self.id, "step")

    @step.setter
    def step(self, value: float) -> None:
        put_number(self.id, "step", value)

    @property
    def digits(self) -> int:
        return int(get_number(self.id, "digits"))

    @digits.setter
    def digits(self, value: int) -> None:
        put_number(self.id, "digits", float(value))

    def choose(self, value: float) -> None:
        """As the user does it."""
        self.act("choose", value)

    def step_by(self, n: float) -> None:
        """So many steps, as the arrow keys do."""
        self.act("step", n)

    def changed(self) -> None:
        """The user changed the value."""
        on_value = self.on_value
        if on_value is not None:
            on_value(self.value)


def give_range(
    control: int, value: float, min: float, max: float, step: float, digits: int
) -> None:
    put_number(control, "digits", float(digits))
    put_number(control, "min", min)
    put_number(control, "max", max)
    put_number(control, "step", step)
    put_number(control, "value", value)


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
        super().__init__(value, min, max, step, digits, on_value, widget="SpinBox")
        if type(self) is SpinBox:
            no_calls(self.id)


class DragNumber(NumberField):
    """A number to drag sideways: `speed` (its `step`) for each pixel, ten times that with Shift, a
    tenth with Alt. A click, or Enter, lets the user type it instead."""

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
        widget: str = "DragNumber",
    ) -> None:
        super().__init__(value, min, max, speed, digits, on_value, widget=widget)
        put_text(self.id, "prefix", prefix)
        put_text(self.id, "suffix", suffix)
        if type(self) is DragNumber:
            no_calls(self.id)

    @property
    def prefix(self) -> str:
        return get_text(self.id, "prefix")

    @prefix.setter
    def prefix(self, value: str) -> None:
        put_text(self.id, "prefix", value)

    @property
    def suffix(self) -> str:
        return get_text(self.id, "suffix")

    @suffix.setter
    def suffix(self, value: str) -> None:
        put_text(self.id, "suffix", value)

    @property
    def typing(self) -> bool:
        """The user types it now."""
        on: int = lib.fin_field_get(self.id, lib.FIN_FIELD_TYPING)
        return on != 0

    @property
    def shown_text(self) -> str:
        """The value, with what goes before and after it."""
        return ffi.string(lib.fin_field_text(self.id, lib.FIN_FIELD_SHOWN)).decode()

    def start_typing(self) -> None:
        self.act("type", 0.0)


class AngleField(DragNumber):
    """An angle: kept in radians (`angle`), shown and dragged in degrees."""

    def __init__(self, angle: float = 0.0, on_angle: Callable[[float], None] | None = None) -> None:
        super().__init__(speed=1.0, digits=1, suffix="°", widget="AngleField")
        self.on_angle = on_angle
        put_number(self.id, "angle", angle)
        if type(self) is AngleField:
            no_calls(self.id)

    @property
    def angle(self) -> float:
        return get_number(self.id, "angle")

    @angle.setter
    def angle(self, value: float) -> None:
        put_number(self.id, "angle", value)

    def changed(self) -> None:
        super().changed()
        on_angle = self.on_angle
        if on_angle is not None:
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
