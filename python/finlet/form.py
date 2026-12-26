"""A UI as JSON: `to_json` writes the controls that a program made, `from_json` makes them again."""

import json
from collections.abc import Callable
from typing import Any, Final

from _finlet import lib

from finlet.bitmap import Bitmap, Canvas, Picture, bitmap_from_base64, decode_bitmap, load_bitmap
from finlet.choices import Calendar, DateField, PictureButton
from finlet.colors import ColorField, ColorPicker, ColorSwatch
from finlet.control import (
    ALIGN_SELVES,
    ALIGNS,
    ANCHORS,
    CURSORS,
    JUSTIFIES,
    Center,
    Control,
    Flex,
    Grid,
    HBox,
    Panel,
    Root,
    Scroll,
    Spacer,
    VBox,
    name_index,
    color_text,
    give_json,
    own_style,
)
from finlet.docks import DockPanel, DockSpace
from finlet.field import AngleField, DragNumber, NumberField, SpinBox, TextInput, VectorField
from finlet.lists import ListView, TreeNode, TreeView
from finlet.panes import Collapsing, InnerWindow, Split, TabPage, Tabs, ZoomView
from finlet.popup import ComboBox, Dropdown, MenuBar, MenuButton, MenuItem
from finlet.rich import UNDERLINES, RichText, Span
from finlet.widgets import (
    ArrowButton,
    Bullet,
    Button,
    Checkbox,
    Label,
    Link,
    ProgressBar,
    RadioButton,
    RadioGroup,
    RangeSlider,
    Selectable,
    Separator,
    Slider,
    Spinner,
    Toggle,
)

FORMAT: Final = "finlet.ui"
VERSION: Final = 1


def tidy(v: float) -> float | int:
    """Without the digits that a 32-bit number does not have, and no ".0"."""
    short = float(f"{v:.7g}")
    return int(short) if short == float(int(short)) else short


class Fields:
    """The fields of a control in JSON: `make` reads them, `save` writes them. A field that is not
    there is `default`; one of another kind, or that nothing reads, is an error with its place."""

    def __init__(self, form: "Form", data: dict[str, Any], path: str) -> None:
        self.form = form
        self.data = data
        self.path = path
        self.known: set[str] = {"type"}

    def wrong(self, name: str, what: str) -> ValueError:
        return ValueError(f"{self.path}.{name}: {what}")

    def has(self, name: str) -> bool:
        self.known.add(name)
        return name in self.data

    # ---- reading ----

    def number(self, name: str, default: float = 0.0) -> float:
        self.known.add(name)
        if name not in self.data:
            return default
        return self._number(name, self.data[name])

    def _number(self, name: str, v: Any) -> float:
        if isinstance(v, float):
            return v
        if isinstance(v, int) and not isinstance(v, bool):
            return float(v)
        raise self.wrong(name, "a number is wanted")

    def whole(self, name: str, default: int = 0) -> int:
        v = self.number(name, float(default))
        if v != float(int(v)):
            raise self.wrong(name, "a whole number is wanted")
        return int(v)

    def flag(self, name: str, default: bool = False) -> bool:
        self.known.add(name)
        if name not in self.data:
            return default
        v = self.data[name]
        if isinstance(v, bool):
            return v
        raise self.wrong(name, "true or false is wanted")

    def text(self, name: str, default: str = "") -> str:
        self.known.add(name)
        if name not in self.data:
            return default
        v = self.data[name]
        if isinstance(v, str):
            return v
        raise self.wrong(name, "a text is wanted")

    def choice(self, name: str, names: tuple[str, ...], default: str) -> str:
        v = self.text(name, default)
        if v not in names:
            raise self.wrong(name, f"{v!r} is none of {', '.join(list(names))}")
        return v

    def color(self, name: str, default: int = 0x000000FF) -> int:
        """ "#rrggbb" or "#rrggbbaa"."""
        if not self.has(name):
            return default
        return self._color(name, self.text(name))

    def _color(self, name: str, v: str) -> int:
        digits = v[1:].lower()
        good = v.startswith("#") and (len(digits) == 6 or len(digits) == 8)
        n = 0
        for ch in digits:
            i = "0123456789abcdef".find(ch)
            good = good and i >= 0
            n = n * 16 + max(i, 0)
        if not good:
            raise self.wrong(name, 'a colour is wanted, as "#rrggbb" or "#rrggbbaa"')
        return n * 256 + 255 if len(digits) == 6 else n

    def _list(self, name: str) -> list[Any]:
        self.known.add(name)
        if name not in self.data:
            return []
        v = self.data[name]
        if isinstance(v, list):
            return v
        raise self.wrong(name, "a list is wanted")

    def numbers(self, name: str) -> list[float]:
        return [self._number(name, v) for v in self._list(name)]

    def sides(self, name: str) -> tuple[float, float, float, float]:
        """One number for all four, or [left, top, right, bottom]."""
        if name in self.data and not isinstance(self.data[name], list):
            v = self.number(name)
            return v, v, v, v
        n = self.numbers(name)
        if len(n) != 4:
            raise self.wrong(name, "four numbers are wanted, or one")
        return n[0], n[1], n[2], n[3]

    def texts(self, name: str) -> list[str]:
        out: list[str] = []
        for v in self._list(name):
            if not isinstance(v, str):
                raise self.wrong(name, "texts are wanted")
            out.append(v)
        return out

    def image(self, name: str = "image") -> Bitmap | None:
        """{"id": ...}, {"uri": ...} or {"base64": ...}; None when there is no such field."""
        if not self.has(name):
            return None
        v = self.data[name]
        if not isinstance(v, dict):
            raise self.wrong(name, 'an object is wanted, with "id", "uri" or "base64"')
        f = Fields(self.form, v, f"{self.path}.{name}")
        smooth = f.flag("smooth", True)
        ways = [way for way in ("id", "uri", "base64") if f.has(way)]
        f.finish()
        if len(ways) != 1:
            raise self.wrong(name, 'one of "id", "uri" and "base64" is wanted')
        way = ways[0]
        text = f.text(way)
        if not text:
            raise f.wrong(way, "it is empty")
        if way == "base64":
            return self.form.keep(f, way, "", text, smooth)
        return self.form.keep(f, way, f"{way} {smooth} {text}", text, smooth)

    def inside(self, name: str) -> "list[Fields]":
        """The objects of a list."""
        out: list[Fields] = []
        for v in self._list(name):
            if not isinstance(v, dict):
                raise self.wrong(name, "a list of objects is wanted")
            out.append(Fields(self.form, v, f"{self.path}.{name}[{len(out)}]"))
        return out

    def controls(self, name: str = "children") -> list[Control]:
        return [make(f) for f in self.inside(name)]

    def content(self) -> Control:
        """What is in it, for a control that has one thing in it: a column of them if they are
        more, or none."""
        c = self.controls()
        return c[0] if len(c) == 1 else VBox().add(*c)

    def finish(self) -> None:
        for name in self.data:
            if name not in self.known:
                raise self.wrong(name, "there is no such field here")

    # ---- writing ----

    def put(self, name: str, value: Any) -> None:
        self.data[name] = value

    def put_number(self, name: str, v: float) -> None:
        self.data[name] = tidy(v)

    def put_texts(self, name: str, values: list[str]) -> None:
        out: list[Any] = []
        for v in values:
            out.append(v)
        self.data[name] = out

    def put_numbers(self, name: str, values: list[float]) -> None:
        out: list[Any] = [tidy(v) for v in values]
        self.data[name] = out

    def put_sides(self, name: str, v: tuple[float, float, float, float]) -> None:
        if v[0] == v[1] == v[2] == v[3]:
            self.put_number(name, v[0])
        else:
            self.put_numbers(name, [v[0], v[1], v[2], v[3]])

    def put_image(self, bitmap: Bitmap | None, name: str = "image") -> None:
        """By its `resource`, else its `uri`, else its pixels."""
        if bitmap is None:
            return
        out: dict[str, Any] = {}
        if bitmap.resource and not self.form.embed:
            out["id"] = bitmap.resource
        elif bitmap.uri and not self.form.embed:
            out["uri"] = bitmap.uri
        else:
            text = bitmap.to_base64()
            if text:
                out["base64"] = text
            elif bitmap.resource:  # (one that the program has not given yet)
                out["id"] = bitmap.resource
            else:
                return
        if not bitmap.smooth:
            out["smooth"] = False
        self.data[name] = out

    def put_controls(self, controls: list[Control], name: str = "children") -> None:
        out: list[Any] = [
            save(self.form, c, f"{self.path}.{name}[{i}]") for i, c in enumerate(controls)
        ]
        if len(out) > 0:
            self.data[name] = out


class Kind:
    def __init__(
        self,
        make: Callable[[Fields], Control],
        save: Callable[[Control, Fields], None] | None,
        without: tuple[str, ...],
    ) -> None:
        self.make = make
        self.save = save
        self.without = without  # general fields that it decides itself


_kinds: dict[str, Kind] = {}


def register(
    name: str,
    make: Callable[[Fields], Control],
    save: Callable[[Control, Fields], None] | None = None,
    without: tuple[str, ...] = (),
) -> None:
    """Makes a widget of the program's own known to `from_json`: `name` is that of its class.

    `make` gets its fields; `save` writes what `make` reads. What every control has (its name,
    size, place in a row, padding and so on) is read and written without them. When `make` works
    without any field, those as it makes them then are left out of the file.
    """
    _kinds[name] = Kind(make, save, without)


class Form:
    """What `from_json` made: `root`, and by their names the controls to give something to do."""

    def __init__(self) -> None:
        self.root = Control()
        self.names: dict[str, Control] = {}
        self.items: dict[str, MenuItem] = {}
        self.groups: dict[str, RadioGroup] = {}
        self.group_list: list[RadioGroup] = []
        self.plain: dict[str, dict[str, str]] = {}  # each type's fields, as `make` leaves them
        self.bitmaps: list[Bitmap] = []
        """Those that `from_json` made, to `free` when the controls are gone."""
        self.embed = False
        self._images: dict[str, Bitmap] = {}
        self._find: Callable[[str], Bitmap | None] | None = None
        self._read: Callable[[str], bytes] | None = None
        self._folder = ""

    def keep(self, f: Fields, way: str, key: str, text: str, smooth: bool) -> Bitmap:
        """The picture of an `image`; the same one for the same ID or URI."""
        known = self._images.get(key)
        if known is not None:
            return known
        find = self._find
        if way == "id" and find is not None:
            found = find(text)
            if found is None:
                raise f.wrong(way, f"the program has no picture {text!r}")
            found.resource = text
            self._images[key] = found
            return found
        try:
            b = self._open(way, text, smooth)
        except ValueError as e:
            raise f.wrong(way, str(e)) from None
        self.bitmaps.append(b)
        if key:
            self._images[key] = b
        return b

    def _open(self, way: str, text: str, smooth: bool) -> Bitmap:
        if way == "base64":
            return bitmap_from_base64(text, smooth)
        if way == "id":  # nobody to ask: it keeps the ID, and shows nothing
            b = Bitmap(0, 0, smooth=smooth)
            b.resource = text
            return b
        read = self._read
        if read is not None:
            b = decode_bitmap(read(text), smooth)
        elif "://" in text or text.startswith("data:"):
            raise ValueError("only a file's path is read without `read_uri`")
        else:
            rooted = text.startswith("/") or text[1:2] == ":"
            b = load_bitmap(
                text if rooted or not self._folder else f"{self._folder}/{text}", smooth
            )
        b.uri = text
        return b

    def control(self, name: str) -> Control:
        c = self.names.get(name)
        if c is None:
            raise KeyError(f"no control is named {name!r}")
        return c

    def _other(self, name: str, what: str) -> TypeError:
        return TypeError(f"{name!r} is no {what}, but a {type(self.control(name)).__name__}")

    def button(self, name: str) -> Button:
        c = self.control(name)
        if isinstance(c, Button):
            return c
        raise self._other(name, "Button")

    def label(self, name: str) -> Label:
        c = self.control(name)
        if isinstance(c, Label):
            return c
        raise self._other(name, "Label")

    def text_input(self, name: str) -> TextInput:
        c = self.control(name)
        if isinstance(c, TextInput):
            return c
        raise self._other(name, "TextInput")

    def number(self, name: str) -> NumberField:
        """A NumberField, SpinBox, DragNumber or AngleField."""
        c = self.control(name)
        if isinstance(c, NumberField):
            return c
        raise self._other(name, "NumberField")

    def checkbox(self, name: str) -> Checkbox:
        """A Checkbox or Toggle."""
        c = self.control(name)
        if isinstance(c, Checkbox):
            return c
        raise self._other(name, "Checkbox")

    def slider(self, name: str) -> Slider:
        c = self.control(name)
        if isinstance(c, Slider):
            return c
        raise self._other(name, "Slider")

    def dropdown(self, name: str) -> Dropdown:
        """A Dropdown or ComboBox."""
        c = self.control(name)
        if isinstance(c, Dropdown):
            return c
        raise self._other(name, "Dropdown")

    def list_view(self, name: str) -> ListView:
        """A ListView or TreeView."""
        c = self.control(name)
        if isinstance(c, ListView):
            return c
        raise self._other(name, "ListView")

    def group(self, name: str) -> RadioGroup:
        g = self.groups.get(name)
        if g is None:
            raise KeyError(f"no radio group is named {name!r}")
        return g

    def item(self, path: str) -> MenuItem:
        """A menu's item, by the texts that lead to it: "File/Save"."""
        i = self.items.get(path)
        if i is None:
            raise KeyError(f"no menu item is at {path!r}")
        return i


def to_json(control: Control, *, embed: bool = False) -> str:
    """A control and all inside it, as they are now. What they call is not in it, nor a password.

    A picture is written as the ID that the program gave it (`Bitmap.resource`), or the file it is
    from (`uri`), or else as base64; with `embed`, always as base64.

    A widget that `register` does not know, or that needs the program (a Table, a Plot), leaves
    its type, its name and its place: `from_json` then wants it registered.
    """
    form = Form()
    form.embed = embed
    root = save(form, control, "root")
    file: dict[str, Any] = {"format": FORMAT, "version": VERSION, "root": root}
    return json.dumps(file, indent=2, ensure_ascii=False) + "\n"


def from_json(
    text: str,
    *,
    find_image: Callable[[str], Bitmap | None] | None = None,
    read_uri: Callable[[str], bytes] | None = None,
    folder: str = "",
) -> Form:
    """Makes the controls of a text from `to_json`. A wrong text is a ValueError with the place.

    `find_image` gives the program's picture of an ID; without it, such a picture stays empty and
    keeps its ID. `read_uri` gives the bytes of a URI's file, by the program's or its engine's own
    loader; without it, a URI is a file's path, from `folder`.
    """
    file: Any = json.loads(text)
    if not isinstance(file, dict):
        raise ValueError(f'"format": "{FORMAT}" is wanted')
    form = Form()
    form._find = find_image
    form._read = read_uri
    form._folder = folder
    top = Fields(form, file, "file")
    if top.text("format") != FORMAT:
        raise top.wrong("format", f'"{FORMAT}" is wanted')
    if top.whole("version") != VERSION:
        raise top.wrong("version", f"this Finlet reads version {VERSION}")
    if not top.has("root"):
        raise top.wrong("root", "a control is wanted")
    root = file["root"]
    if not isinstance(root, dict):
        raise top.wrong("root", "a control is wanted")
    top.finish()
    form.root.destroy()
    form.root = make(Fields(form, root, "root"))
    return form


def make(f: Fields) -> Control:
    name = f.text("type")
    kind = _kinds.get(name)
    if kind is None:
        raise f.wrong("type", f"{name!r} is no widget that is known here (see `register`)")
    c = kind.make(f)
    read_general(c, f)
    f.finish()
    if c.name:
        if c.name in f.form.names:
            raise f.wrong("name", f"another control is named {c.name!r}")
        f.form.names[c.name] = c
    return c


def save(form: Form, c: Control, path: str) -> dict[str, Any]:
    name = type(c).__name__
    f = Fields(form, {"type": name}, path)
    if c.name:
        if c.name in form.names:
            raise f.wrong("name", f"another control is named {c.name!r}")
        form.names[c.name] = c
        f.put("name", c.name)
    kind = _kinds.get(name)
    write = kind.save if kind is not None else None
    if kind is not None and name not in form.plain:
        form.plain[name] = {}
        plain = Fields(Form(), {}, name)
        try:
            made = kind.make(plain)
        except ValueError:  # (it cannot do without its fields)
            pass
        else:
            if write is not None:
                write(made, plain)
            write_general(made, plain, kind.without)
            for key in plain.data:
                form.plain[name][key] = json.dumps(plain.data[key])
            made.destroy()
        plain.form.root.destroy()
    if write is not None:
        write(c, f)
    without: tuple[str, ...] = ()
    if kind is not None:
        without = kind.without
    write_general(c, f, without)
    data = f.data
    out: dict[str, Any] = {}
    same: dict[str, str] = {}
    if name in form.plain:
        same = form.plain[name]
    for key in data:
        if key == "children" or key not in same or json.dumps(data[key]) != same[key]:
            out[key] = data[key]
    if "children" in out:  # last, as it is long
        out["children"] = out.pop("children")
    return out


# ---- what every control has ----

NUMBERS: Final[list[tuple[str, int]]] = [
    ("grow", lib.FIN_GROW),
    ("shrink", lib.FIN_SHRINK),
    ("basis", lib.FIN_BASIS),
    ("opacity", lib.FIN_OPACITY),
    ("scale", lib.FIN_SCALE),
    ("z_index", lib.FIN_Z),
]
FLAGS: Final[list[tuple[str, int]]] = [
    ("visible", lib.FIN_VISIBLE),
    ("disabled", lib.FIN_DISABLED),
    ("focusable", lib.FIN_FOCUSABLE),
    ("modal", lib.FIN_MODAL),
    ("takes_mouse", lib.FIN_TAKES_POINTER),
    ("clips", lib.FIN_CLIPS),
]
PAIRS: Final[list[tuple[str, str, int]]] = [
    ("x", "y", lib.FIN_POSITION),
    ("width", "height", lib.FIN_SIZE),
    ("min_width", "min_height", lib.FIN_MIN_SIZE),
    ("max_width", "max_height", lib.FIN_MAX_SIZE),
]
SELVES: Final[list[tuple[str, int]]] = [
    ("align_self", lib.FIN_ALIGN_SELF),
    ("justify_self", lib.FIN_JUSTIFY_SELF),
]


def read_general(c: Control, f: Fields) -> None:
    if f.has("name"):
        c.name = f.text("name")
    if f.has("classes"):
        c.set_classes(f.text("classes"))
    if f.has("tooltip"):
        c.tooltip = f.text("tooltip")
    for first, second, what in PAIRS:
        a = f.has(first)
        b = f.has(second)
        if a or b:
            was = c._two(what)
            give(c, f, first, what, f.number(first, was[0]), f.number(second, was[1]))
    for name, what in NUMBERS:
        if f.has(name):
            give(c, f, name, what, f.number(name))
    for name, what in FLAGS:
        if f.has(name):
            give(c, f, name, what, 1.0 if f.flag(name) else 0.0)
    for name, what in SELVES:
        if f.has(name):
            choice = f.choice(name, ALIGN_SELVES, "auto")
            give(c, f, name, what, float(name_index(ALIGN_SELVES, choice, name)))
    if f.has("anchor"):
        if isinstance(f.data["anchor"], str):
            anchor = f.text("anchor")
            if anchor and anchor not in ANCHORS:
                raise f.wrong("anchor", f"no anchor is named {anchor!r}")
            c.set_anchor(anchor)
        else:
            left, top, right, bottom = f.sides("anchor")
            give(c, f, "anchor", lib.FIN_ANCHOR, left, top, right, bottom)
    if f.has("offset"):
        left, top, right, bottom = f.sides("offset")
        give(c, f, "offset", lib.FIN_OFFSET, left, top, right, bottom)
    if f.has("cursor"):
        cursor = f.text("cursor")
        if cursor and cursor not in CURSORS:
            raise f.wrong("cursor", f"no cursor is named {cursor!r}")
        c.set_cursor(cursor)
    if f.has("padding"):
        left, top, right, bottom = f.sides("padding")
        c.set_padding(left, top, right, bottom)
    if f.has("margin"):
        left, top, right, bottom = f.sides("margin")
        c.set_margin(left, top, right, bottom)
    if f.has("gap"):
        c.set_number("gap", f.number("gap"))
    if f.has("style"):
        style = f.data["style"]
        if not isinstance(style, dict):
            raise f.wrong("style", "an object is wanted")
        own = Fields(f.form, style, f"{f.path}.style")
        for name in style:
            if isinstance(style[name], str):
                c.set_color(name, own.color(name))
            elif style[name] is None or isinstance(style[name], dict):
                try:
                    give_json(c.id, name, json.dumps(style[name]))
                except ValueError as e:
                    raise own.wrong(name, str(e)) from None
            else:
                c.set_number(name, own.number(name))


def give(
    c: Control,
    f: Fields,
    name: str,
    what: int,
    a: float,
    b: float = 0.0,
    left: float = 0.0,
    right: float = 0.0,
) -> None:
    if lib.fin_set(c.id, what, a, b, left, right) == 0:
        raise f.wrong(name, "a control cannot have that")


def write_general(c: Control, f: Fields, without: tuple[str, ...]) -> None:
    own = own_style(c.id)
    if "classes" not in without:
        f.put("classes", own.classes)
    f.put("tooltip", c.tooltip)
    for first, second, what in PAIRS:
        if first not in without:
            pair = c._two(what)
            f.put_number(first, pair[0])
            f.put_number(second, pair[1])
    for name, what in NUMBERS:
        if name not in without:
            f.put_number(name, c._one(what))
    for name, what in FLAGS:
        if name not in without:
            f.put(name, c._one(what) != 0.0)
    for name, what in SELVES:
        f.put(name, ALIGN_SELVES[int(c._one(what))])
    box = c._four(lib.FIN_ANCHOR)
    named = ""
    for anchor in ANCHORS:
        if ANCHORS[anchor] == box:
            named = anchor
    if named or box[0] < 0.0:
        f.put("anchor", named)
    else:
        f.put_sides("anchor", box)
    f.put_sides("offset", c._four(lib.FIN_OFFSET))
    cursor = int(c._one(lib.FIN_CURSOR))
    f.put("cursor", CURSORS[cursor] if cursor >= 0 else "")
    for name in own.sides:
        if name not in without:
            f.put_sides(name, own.sides[name])
    style: dict[str, Any] = {}
    for name in own.numbers:
        if name == "gap":
            f.put_number(name, own.numbers[name])
        else:
            style[name] = tidy(own.numbers[name])
    for name in own.colors:
        style[name] = color_text(own.colors[name])
    for name in own.others:
        style[name] = json.loads(own.others[name])
    if len(style) > 0:
        f.put("style", style)


# ---- the widgets ----


def _inside(c: Control, f: Fields) -> None:
    f.put_controls(c.children)


def _make_control(f: Fields) -> Control:
    return Control().add(*f.controls())


def _make_panel(f: Fields) -> Control:
    return Panel().add(*f.controls())


def _make_root(f: Fields) -> Control:
    return Root().add(*f.controls())


def _make_center(f: Fields) -> Control:
    return Center().add(*f.controls())


def _make_spacer(f: Fields) -> Control:
    return Spacer()


def _flex(c: Flex, f: Fields) -> Control:
    """How it lays out, and what is in it."""
    align = f.choice("align", ALIGNS, "stretch")
    justify = f.choice("justify", JUSTIFIES, "start")
    lib.fin_set(c.id, lib.FIN_ALIGN, float(name_index(ALIGNS, align, "align")), 0.0, 0.0, 0.0)
    lib.fin_set(
        c.id, lib.FIN_JUSTIFY, float(name_index(JUSTIFIES, justify, "justify")), 0.0, 0.0, 0.0
    )
    lib.fin_set(c.id, lib.FIN_WRAP, 1.0 if f.flag("wrap") else 0.0, 0.0, 0.0, 0.0)
    return c.add(*f.controls())


def _make_flex(f: Fields) -> Control:
    return _flex(Flex(f.choice("direction", DIRECTIONS, "row")), f)


def _make_hbox(f: Fields) -> Control:
    return _flex(HBox(), f)


def _make_vbox(f: Fields) -> Control:
    return _flex(VBox(), f)


def _save_flex(c: Control, f: Fields) -> None:
    if type(c).__name__ == "Flex":
        f.put("direction", DIRECTIONS[int(c._one(lib.FIN_DIRECTION))])
    f.put("align", ALIGNS[int(c._one(lib.FIN_ALIGN))])
    f.put("justify", JUSTIFIES[int(c._one(lib.FIN_JUSTIFY))])
    f.put("wrap", c._one(lib.FIN_WRAP) != 0.0)
    f.put_controls(c.children)


def _make_grid(f: Fields) -> Control:
    return Grid(max(f.whole("columns", 2), 1)).add(*f.controls())


def _save_grid(c: Control, f: Fields) -> None:
    f.put_number("columns", c._one(lib.FIN_COLUMNS))
    f.put_controls(c.children)


def _make_scroll(f: Fields) -> Control:
    return Scroll(f.content(), horizontal=f.flag("horizontal"), vertical=f.flag("vertical", True))


def _save_scroll(c: Control, f: Fields) -> None:
    across, down = c._two(lib.FIN_SCROLL_AXES)
    f.put("horizontal", across != 0.0)
    f.put("vertical", down != 0.0)
    f.put_controls(c.children)


def _make_label(f: Fields) -> Control:
    return Label(
        f.text("text"),
        align=f.choice("align", ("left", "center", "right"), "left"),
        valign=f.choice("valign", ("top", "center", "bottom"), "center"),
        wrap=f.flag("wrap"),
        overflow=f.choice("overflow", ("visible", "clip", "ellipsis"), "visible"),
    )


def _make_bullet(f: Fields) -> Control:
    c = Bullet(f.text("text"), f.flag("wrap"))
    c.align = f.choice("align", ("left", "center", "right"), c.align)
    c.valign = f.choice("valign", ("top", "center", "bottom"), c.valign)
    c.overflow = f.choice("overflow", ("visible", "clip", "ellipsis"), c.overflow)
    return c


def _save_label(c: Control, f: Fields) -> None:
    if isinstance(c, Label):
        f.put("text", c.text)
        f.put("align", c.align)
        f.put("valign", c.valign)
        f.put("wrap", c.wrap)
        f.put("overflow", c.overflow)


def _make_rich(f: Fields) -> Control:
    c = RichText(f.text("markup"), align=f.choice("align", ("left", "center", "right"), "left"))
    spans: list[Span] = []
    for one in f.inside("spans"):
        spans.append(
            Span(
                one.text("text"),
                bold=one.flag("bold"),
                italic=one.flag("italic"),
                code=one.flag("code"),
                strike=one.flag("strike"),
                underline=one.choice("underline", UNDERLINES, "none"),
                color=one.color("color", 0),
                background=one.color("background", 0),
                underline_color=one.color("underline_color", 0),
                size=one.number("size"),
                family=one.text("family"),
                link=one.text("link"),
            )
        )
        one.finish()
    if len(spans) > 0:
        c.set_spans(spans)
    return c


def _save_rich(c: Control, f: Fields) -> None:
    if not isinstance(c, RichText):
        return
    f.put("align", c.align)
    f.put("markup", c.markup)
    out: list[Any] = []
    for s in c.spans:
        one: dict[str, Any] = {"text": s.text}
        for name, on in (
            ("bold", s.bold),
            ("italic", s.italic),
            ("code", s.code),
            ("strike", s.strike),
        ):
            if on:
                one[name] = True
        if s.underline != "none":
            one["underline"] = s.underline
        for name, color in (
            ("color", s.color),
            ("background", s.background),
            ("underline_color", s.underline_color),
        ):
            if color != 0:
                one[name] = color_text(color)
        if s.size > 0.0:
            one["size"] = tidy(s.size)
        if s.family:
            one["family"] = s.family
        if s.link:
            one["link"] = s.link
        out.append(one)
    if len(out) > 0:
        f.put("spans", out)


def _make_button(f: Fields) -> Control:
    c = Button(f.text("text"))
    c.checked = f.flag("checked")
    return c


def _make_link(f: Fields) -> Control:
    return Link(f.text("text"), url=f.text("url"))


def _make_selectable(f: Fields) -> Control:
    return Selectable(f.text("text"), f.flag("checked"))


def _make_arrow(f: Fields) -> Control:
    return ArrowButton(f.choice("direction", ("left", "right", "up", "down"), "right"))


def _save_button(c: Control, f: Fields) -> None:
    if isinstance(c, ArrowButton):
        f.put("direction", c.direction)
    elif isinstance(c, Button):
        f.put("text", c.text)
        if isinstance(c, Link):
            f.put("url", c.url)
        elif isinstance(c, MenuButton):
            _put_items(f, "items", c.items)
        else:
            f.put("checked", c.checked)


def _make_menu_button(f: Fields) -> Control:
    text = f.text("text")
    return MenuButton(text, _items(f, "items", text))


def _make_spinner(f: Fields) -> Control:
    return Spinner()


def _make_checkbox(f: Fields) -> Control:
    c = Checkbox(f.text("text"), f.flag("checked"))
    if f.flag("mixed"):
        c.mixed = True
    return c


def _make_toggle(f: Fields) -> Control:
    return Toggle(f.text("text"), f.flag("on"))


def _save_checkbox(c: Control, f: Fields) -> None:
    if isinstance(c, Checkbox):
        f.put("text", c.text)
        if isinstance(c, Toggle):
            f.put("on", c.on)
        else:
            f.put("checked", c.checked)
            f.put("mixed", c.mixed)


def _group(form: Form, name: str) -> RadioGroup:
    known = form.groups.get(name)
    if known is not None:
        return known
    group = RadioGroup()
    form.groups[name] = group
    return group


def _make_radio(f: Fields) -> Control:
    group = _group(f.form, f.text("group"))
    text = f.text("text")
    value = f.text("value", text)
    c = RadioButton(text, group, value)
    if f.flag("checked"):
        group.value = value
    return c


def _save_radio(c: Control, f: Fields) -> None:
    if isinstance(c, RadioButton):
        groups = f.form.group_list
        at = -1
        for i in range(len(groups)):
            if groups[i] is c.group:
                at = i
        if at < 0:
            at = len(groups)
            groups.append(c.group)
        f.put("group", f"group {at + 1}")
        f.put("text", c.text)
        if c.value != c.text:
            f.put("value", c.value)
        if c.value and c.group.value == c.value:
            f.put("checked", True)


def _make_slider(f: Fields) -> Control:
    low = f.number("min")
    high = f.number("max", 1.0)
    return Slider(
        f.number("value"),
        low,
        high,
        f.number("step"),
        vertical=f.flag("vertical"),
        logarithmic=f.flag("logarithmic"),
    )


def _save_slider(c: Control, f: Fields) -> None:
    if isinstance(c, Slider):
        f.put_number("value", c.value)
        f.put_number("min", c.min)
        f.put_number("max", c.max)
        f.put_number("step", c.step)
        f.put("vertical", c.vertical)
        f.put("logarithmic", c.logarithmic)


def _make_range(f: Fields) -> Control:
    low = f.number("min")
    high = f.number("max", 1.0)
    return RangeSlider(f.number("low"), f.number("high", 1.0), low, high, f.number("step"))


def _save_range(c: Control, f: Fields) -> None:
    if isinstance(c, RangeSlider):
        f.put_number("low", c.low)
        f.put_number("high", c.high)
        f.put_number("min", c.min)
        f.put_number("max", c.max)
        f.put_number("step", c.step)


def _make_progress(f: Fields) -> Control:
    return ProgressBar(f.number("value"), f.text("text"), busy=f.flag("busy"))


def _save_progress(c: Control, f: Fields) -> None:
    if isinstance(c, ProgressBar):
        f.put_number("value", c.value)
        f.put("text", c.text)
        f.put("busy", c.busy)


def _make_separator(f: Fields) -> Control:
    return Separator(f.flag("vertical"), f.text("text"))


def _save_separator(c: Control, f: Fields) -> None:
    if isinstance(c, Separator):
        f.put("vertical", c.vertical)
        f.put("text", c.text)


def _make_text(f: Fields) -> Control:
    c = TextInput(
        f.text("text"),
        placeholder=f.text("placeholder"),
        password=f.flag("password"),
        multiline=f.flag("multiline"),
        max_length=f.whole("max_length"),
        kind=f.text("kind", "text"),
    )
    c.rows = f.whole("rows", c.rows)
    c.columns = f.number("columns", c.columns)
    return c


def _save_text(c: Control, f: Fields) -> None:
    if isinstance(c, TextInput):
        f.put("password", c.password)
        f.put("text", "" if c.password else c.text)
        f.put("placeholder", c.placeholder)
        f.put("multiline", c.multiline)
        f.put_number("max_length", float(c.max_length))
        if not c.password and not c.multiline:
            f.put("kind", c.kind)
        f.put_number("rows", float(c.rows))
        f.put_number("columns", c.columns)


def _numbers_of(c: NumberField, f: Fields) -> Control:
    c.placeholder = f.text("placeholder")
    c.columns = f.number("columns", c.columns)
    return c


def _make_number(f: Fields) -> Control:
    low = f.number("min", -1.0e15)
    high = f.number("max", 1.0e15)
    c = NumberField(f.number("value"), low, high, f.number("step", 1.0), f.whole("digits"))
    return _numbers_of(c, f)


def _make_spin(f: Fields) -> Control:
    low = f.number("min")
    high = f.number("max", 100.0)
    c = SpinBox(f.number("value"), low, high, f.number("step", 1.0), f.whole("digits"))
    return _numbers_of(c, f)


def _make_drag(f: Fields) -> Control:
    c = DragNumber(
        f.number("value"),
        f.number("min", -1.0e15),
        f.number("max", 1.0e15),
        f.number("speed", 1.0),
        f.whole("digits"),
        prefix=f.text("prefix"),
        suffix=f.text("suffix"),
    )
    return _numbers_of(c, f)


def _save_number(c: Control, f: Fields) -> None:
    if isinstance(c, NumberField):
        f.put_number("value", c.value)
        f.put_number("min", c.min)
        f.put_number("max", c.max)
        f.put_number("digits", float(c.digits))
        f.put("placeholder", c.placeholder)
        f.put_number("columns", c.columns)
        if isinstance(c, DragNumber):
            f.put_number("speed", c.step)
            f.put("prefix", c.prefix)
            f.put("suffix", c.suffix)
        else:
            f.put_number("step", c.step)


def _make_angle(f: Fields) -> Control:
    return AngleField(f.number("angle"))


def _save_angle(c: Control, f: Fields) -> None:
    if isinstance(c, AngleField):
        f.put_number("angle", c.angle)


def _make_vector(f: Fields) -> Control:
    return VectorField(
        f.numbers("values"),
        min=f.number("min", -1.0e15),
        max=f.number("max", 1.0e15),
        speed=f.number("speed", 0.1),
        digits=f.whole("digits", 2),
    )


def _save_vector(c: Control, f: Fields) -> None:
    if isinstance(c, VectorField):
        f.put_numbers("values", c.values)
        if len(c.fields) > 0:
            one = c.fields[0]
            f.put_number("min", one.min)
            f.put_number("max", one.max)
            if one.step != 0.1:
                f.put_number("speed", one.step)
            if one.digits != 2:
                f.put_number("digits", float(one.digits))


def _make_dropdown(f: Fields) -> Control:
    return Dropdown(f.texts("options"), f.whole("selected"))


def _make_combo(f: Fields) -> Control:
    c = ComboBox(
        f.texts("options"), f.whole("selected", -1), free=f.flag("free"), rows=f.whole("rows", 10)
    )
    if f.has("value"):
        c.typed = f.text("value")
    return c


def _save_dropdown(c: Control, f: Fields) -> None:
    if isinstance(c, Dropdown):
        f.put_texts("options", c.choices)
        f.put_number("selected", float(c.selected))
        if isinstance(c, ComboBox):
            f.put("free", c.free)
            f.put_number("rows", float(c.rows))
            if c.selected < 0:
                f.put("value", c.typed)


def _date(f: Fields) -> tuple[int, int, int]:
    if not f.has("date"):
        return 2000, 1, 1
    n = f.numbers("date")
    if len(n) != 3:
        raise f.wrong("date", "[year, month, day] is wanted")
    return int(n[0]), int(n[1]), int(n[2])


def _make_calendar(f: Fields) -> Control:
    return Calendar(_date(f), sunday_first=f.flag("sunday_first"))


def _make_date(f: Fields) -> Control:
    return DateField(_date(f))


def _save_date(c: Control, f: Fields) -> None:
    if isinstance(c, Calendar):
        year, month, day = c.date
        f.put_numbers("date", [float(year), float(month), float(day)])
        f.put("sunday_first", c.sunday_first)
    elif isinstance(c, DateField):
        year, month, day = c.date
        f.put_numbers("date", [float(year), float(month), float(day)])


def _make_picker(f: Fields) -> Control:
    return ColorPicker(f.color("color"), alpha=f.flag("alpha", True))


def _make_color_field(f: Fields) -> Control:
    return ColorField(f.color("color"), alpha=f.flag("alpha", True))


def _make_swatch(f: Fields) -> Control:
    return ColorSwatch(f.color("color"))


def _save_color(c: Control, f: Fields) -> None:
    if isinstance(c, ColorPicker):
        f.put("color", color_text(c.color))
        f.put("alpha", c.alpha.parent is not None)
    elif isinstance(c, ColorSwatch):
        f.put("color", color_text(c.color))
        if isinstance(c, ColorField):
            f.put("alpha", c.alpha)


def _make_list(f: Fields) -> Control:
    c = ListView(
        f.texts("items"),
        multiple=f.flag("multiple"),
        row_height=f.number("row_height", 24.0),
        wrap=f.flag("wrap"),
        follow=f.flag("follow"),
    )
    c.selected = f.whole("selected", -1)
    return c


def _save_list(c: Control, f: Fields) -> None:
    if isinstance(c, TreeView):
        _put_nodes(f, "nodes", c.nodes)
        f.put("multiple", c.multiple)
        f.put_number("row_height", c.row_height)
        f.put("wrap", c.wrap)
    elif isinstance(c, ListView):
        f.put_texts("items", c.items)
        f.put_number("selected", float(c.selected))
        f.put("multiple", c.multiple)
        f.put_number("row_height", c.row_height)
        f.put("wrap", c.wrap)
        f.put("follow", c.follow)


def _make_tree(f: Fields) -> Control:
    c = TreeView(_nodes(f, "nodes"), row_height=f.number("row_height", 24.0), wrap=f.flag("wrap"))
    c.multiple = f.flag("multiple")
    return c


def _nodes(f: Fields, name: str) -> list[TreeNode]:
    out: list[TreeNode] = []
    for n in f.inside(name):
        out.append(TreeNode(n.text("text"), _nodes(n, "nodes"), open=n.flag("open")))
        n.finish()
    return out


def _put_nodes(f: Fields, name: str, nodes: list[TreeNode]) -> None:
    out: list[Any] = []
    for n in nodes:
        k = Fields(f.form, {}, f.path)
        k.put("text", n.text)
        if n.open:
            k.put("open", True)
        if len(n.children) > 0:
            _put_nodes(k, "nodes", n.children)
        out.append(k.data)
    f.data[name] = out


def _items(f: Fields, name: str, path: str) -> list[MenuItem]:
    out: list[MenuItem] = []
    for i in f.inside(name):
        text = i.text("text")
        at = f"{path}/{text}"
        item = MenuItem(
            text,
            shortcut=i.text("shortcut"),
            checked=i.flag("checked"),
            enabled=i.flag("enabled", True),
            items=_items(i, "items", at) if i.has("items") else None,
        )
        i.finish()
        if not item.is_separator:
            f.form.items[at] = item
        out.append(item)
    return out


def _put_items(f: Fields, name: str, items: list[MenuItem]) -> None:
    out: list[Any] = []
    for i in items:
        k = Fields(f.form, {}, f.path)
        k.put("text", i.text)
        if i.shortcut:
            k.put("shortcut", i.shortcut)
        if i.checked:
            k.put("checked", True)
        if not i.enabled:
            k.put("enabled", False)
        more = i.items
        if more is not None:
            _put_items(k, "items", more)
        out.append(k.data)
    f.data[name] = out


def _make_menu_bar(f: Fields) -> Control:
    c = MenuBar()
    for m in f.inside("menus"):
        text = m.text("text")
        c.add_menu(text, _items(m, "items", text))
        m.finish()
    return c


def _save_menu_bar(c: Control, f: Fields) -> None:
    if isinstance(c, MenuBar):
        out: list[Any] = []
        for t in c.titles:
            m = Fields(f.form, {"text": t.text}, f.path)
            _put_items(m, "items", t.items)
            out.append(m.data)
        f.data["menus"] = out


def _make_split(f: Fields) -> Control:
    c = Split(f.choice("direction", DIRECTIONS, "row"))
    weights = f.numbers("weights")
    sizes = f.numbers("sizes")
    panes = f.controls()
    for i in range(len(panes)):
        c.add_pane(
            panes[i],
            weights[i] if i < len(weights) else 1.0,
            sizes[i] if i < len(sizes) else -1.0,
        )
    return c


def _save_split(c: Control, f: Fields) -> None:
    if isinstance(c, Split):
        f.put("direction", c.direction)
        if any(w != 1.0 for w in c.weights):
            f.put_numbers("weights", c.weights)
        if any(s >= 0.0 for s in c.sizes):
            f.put_numbers("sizes", c.sizes)
        f.put_controls(c.panes)


def _make_page(f: Fields) -> Control:
    return TabPage(f.text("title")).add(*f.controls())


def _save_page(c: Control, f: Fields) -> None:
    if isinstance(c, TabPage):
        f.put("title", c.title)
        if isinstance(c, DockPanel):
            if c.key != c.title:
                f.put("key", c.key)
            f.put("closable", c.on_close is not None)
        f.put_controls(c.children)


def _make_dock_panel(f: Fields) -> Control:
    title = f.text("title")
    p = DockPanel(title, key=f.text("key"), closable=f.flag("closable"))
    p.add(*f.controls())
    return p


def _make_tabs(f: Fields) -> Control:
    c = Tabs()
    for page in f.controls():
        if not isinstance(page, TabPage):
            raise f.wrong("children", "TabPages are wanted")
        c.add_page(page)
    selected = f.whole("selected")
    if len(c.pages) > 0:
        if not 0 <= selected < len(c.pages):
            raise f.wrong("selected", "there is no such page")
        c.selected = selected
    return c


def _save_tabs(c: Control, f: Fields) -> None:
    if isinstance(c, Tabs):
        f.put_number("selected", float(c.selected))
        pages: list[Control] = []
        for p in c.pages:
            pages.append(p)
        f.put_controls(pages)


def _make_docks(f: Fields) -> Control:
    center = f.controls("center")
    if len(center) > 1:
        raise f.wrong("center", "one control is wanted")
    c = DockSpace(center[0] if len(center) > 0 else None)
    for p in f.controls():
        if not isinstance(p, DockPanel):
            raise f.wrong("children", "DockPanels are wanted")
        c.dock(p)
    lines = f.texts("layout")
    if len(lines) > 0 and not c.load_layout("\n".join(lines)):
        raise f.wrong("layout", "this is no layout")
    return c


def _save_docks(c: Control, f: Fields) -> None:
    if isinstance(c, DockSpace):
        center = c.center
        if center is not None:
            f.put_controls([center], "center")
        panels: list[Control] = []
        for p in c.panels:
            panels.append(p)
        f.put_controls(panels)
        if len(panels) > 0:
            f.put_texts("layout", c.save_layout().strip().split("\n"))


def _make_collapsing(f: Fields) -> Control:
    return Collapsing(f.text("text"), *f.controls(), is_open=f.flag("open"))


def _save_collapsing(c: Control, f: Fields) -> None:
    if isinstance(c, Collapsing):
        f.put("text", c.header.text)
        f.put("open", c.is_open)
        f.put_controls(c.body.children)


def _make_inner(f: Fields) -> Control:
    c = InnerWindow(
        f.text("title"),
        f.content() if f.has("children") else None,
        resizable=f.flag("resizable", True),
        collapsible=f.flag("collapsible", True),
        width=f.number("width"),
        height=f.number("height"),
    )
    if f.flag("folded"):
        c.fold(True)
        f.known.discard("height")
        f.data = {k: f.data[k] for k in f.data if k != "height"}
    return c


def _save_inner(c: Control, f: Fields) -> None:
    if isinstance(c, InnerWindow):
        f.put("title", c.title)
        f.put("resizable", len(c.edges) > 0)
        f.put("collapsible", c.collapsible)
        f.put("folded", c.folded)
        width, height = c._two(lib.FIN_SIZE)
        f.put_number("width", width)
        f.put_number("height", c._height if c.folded else height)
        f.put_controls(c.body.children)


def _make_zoom(f: Fields) -> Control:
    c = ZoomView(
        f.content(),
        zoom=f.number("zoom", 1.0),
        least=f.number("least", 0.1),
        most=f.number("most", 8.0),
    )
    c.move_view(f.number("view_x"), f.number("view_y"))
    return c


def _save_zoom(c: Control, f: Fields) -> None:
    if isinstance(c, ZoomView):
        f.put_number("zoom", c.zoom)
        f.put_number("least", c.least)
        f.put_number("most", c.most)
        f.put_number("view_x", c.view_x)
        f.put_number("view_y", c.view_y)
        f.put_controls([c.content])


FITS: Final = ("contain", "cover", "stretch", "none")


def _make_picture(f: Fields) -> Control:
    return Picture(f.image(), f.choice("fit", FITS, "contain"), f.color("tint", 0xFFFFFFFF))


def _make_picture_button(f: Fields) -> Control:
    b = f.image()
    return PictureButton(
        b if b is not None else Bitmap(0, 0), text=f.text("text"), size=f.number("size")
    )


def _save_picture(c: Control, f: Fields) -> None:
    if isinstance(c, Picture):
        f.put_image(c.bitmap)
        f.put("fit", c.fit)
        f.put("tint", color_text(c.tint))
    elif isinstance(c, PictureButton):
        f.put_image(c.bitmap)
        f.put("text", c.text)
        f.put_number("size", c.size)


def _make_canvas(f: Fields) -> Control:
    c = Canvas(max(f.whole("picture_width"), 0), max(f.whole("picture_height"), 0))
    c.brush_size = f.number("brush_size")
    c.zooms = f.flag("zooms", True)
    for one in f.inside("layers"):
        layer = c.add_layer(one.image(), one.text("name"))
        layer.visible = one.flag("visible", True)
        layer.opacity = one.number("opacity", 1.0)
        one.finish()
    return c


def _save_canvas(c: Control, f: Fields) -> None:
    if isinstance(c, Canvas):
        f.put_number("picture_width", float(c.canvas_width))
        f.put_number("picture_height", float(c.canvas_height))
        f.put_number("brush_size", c.brush_size)
        f.put("zooms", c.zooms)
        out: list[Any] = []
        for layer in c.layers:
            one = Fields(f.form, {}, f.path)
            if layer.name:
                one.put("name", layer.name)
            if not layer.visible:
                one.put("visible", False)
            if layer.opacity != 1.0:
                one.put_number("opacity", layer.opacity)
            one.put_image(layer.bitmap)
            out.append(one.data)
        f.data["layers"] = out


DIRECTIONS: Final = ("row", "column")

register("Picture", _make_picture, _save_picture)
register("PictureButton", _make_picture_button, _save_picture)
register("Canvas", _make_canvas, _save_canvas)
register("Control", _make_control, _inside)
register("Panel", _make_panel, _inside)
register("Root", _make_root, _inside)
register("Center", _make_center, _inside)
register("Spacer", _make_spacer)
register("Flex", _make_flex, _save_flex)
register("HBox", _make_hbox, _save_flex)
register("VBox", _make_vbox, _save_flex)
register("Grid", _make_grid, _save_grid)
register("Scroll", _make_scroll, _save_scroll)
register("Label", _make_label, _save_label)
register("Bullet", _make_bullet, _save_label)
register("RichText", _make_rich, _save_rich, ("focusable",))
register("Button", _make_button, _save_button)
register("Link", _make_link, _save_button)
register("Selectable", _make_selectable, _save_button)
register("ArrowButton", _make_arrow, _save_button)
register("MenuButton", _make_menu_button, _save_button)
register("Spinner", _make_spinner)
register("Checkbox", _make_checkbox, _save_checkbox)
register("Toggle", _make_toggle, _save_checkbox)
register("RadioButton", _make_radio, _save_radio)
register("Slider", _make_slider, _save_slider)
register("RangeSlider", _make_range, _save_range)
register("ProgressBar", _make_progress, _save_progress)
register("Separator", _make_separator, _save_separator)
register("TextInput", _make_text, _save_text)
register("NumberField", _make_number, _save_number)
register("SpinBox", _make_spin, _save_number)
register("DragNumber", _make_drag, _save_number)
register("AngleField", _make_angle, _save_angle)
register("VectorField", _make_vector, _save_vector)
register("Dropdown", _make_dropdown, _save_dropdown)
register("ComboBox", _make_combo, _save_dropdown)
register("Calendar", _make_calendar, _save_date)
register("DateField", _make_date, _save_date)
register("ColorPicker", _make_picker, _save_color)
register("ColorField", _make_color_field, _save_color)
register("ColorSwatch", _make_swatch, _save_color)
register("ListView", _make_list, _save_list)
register("TreeView", _make_tree, _save_list)
register("MenuBar", _make_menu_bar, _save_menu_bar)
register("Split", _make_split, _save_split)
register("TabPage", _make_page, _save_page, ("visible",))
register("DockPanel", _make_dock_panel, _save_page, ("visible",))
register("Tabs", _make_tabs, _save_tabs)
register("DockSpace", _make_docks, _save_docks)
register("Collapsing", _make_collapsing, _save_collapsing)
register("InnerWindow", _make_inner, _save_inner, ("width", "z_index"))
register("ZoomView", _make_zoom, _save_zoom)
