"""A text whose parts look different, with links in it. It is Finlet's own, in C++ (rich.hpp)."""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.app import open_url
from finlet.control import Control, get_text, no_calls, put_text

UNDERLINES: Final = ("none", "line", "wavy")


class Span:
    """A part of a text that looks the same all through. What it does not say is as the style has it."""

    def __init__(
        self,
        text: str,
        *,
        bold: bool = False,
        italic: bool = False,
        code: bool = False,
        strike: bool = False,
        underline: str = "none",
        color: int = 0,
        background: int = 0,
        underline_color: int = 0,
        size: float = 0.0,
        family: str = "",
        link: str = "",
    ) -> None:
        if underline not in UNDERLINES:
            raise ValueError(f"underline: {underline!r} is none of {', '.join(list(UNDERLINES))}")
        self.text = text
        self.bold = bold
        self.italic = italic
        self.code = code
        """In the system's font for code."""
        self.strike = strike
        self.underline = underline
        """none, line or wavy."""
        self.color = color
        self.background = background
        self.underline_color = underline_color
        """0: that of the text."""
        self.size = size
        self.family = family
        self.link = link
        """What a click on it gives to `on_link`."""

    def look(self) -> int:
        n = 0
        if self.bold:
            n += lib.FIN_SPAN_BOLD
        if self.italic:
            n += lib.FIN_SPAN_ITALIC
        if self.code:
            n += lib.FIN_SPAN_CODE
        if self.strike:
            n += lib.FIN_SPAN_STRIKE
        if self.underline == "line":
            n += lib.FIN_SPAN_UNDERLINE
        if self.underline == "wavy":
            n += lib.FIN_SPAN_WAVY
        return n


class RichText(Control):
    """Text with marks: **bold**, *italic*, __underlined__, ~~struck out~~, `code` and [text](link).

    A backslash before a mark makes it a character. `set_spans` gives the parts instead, with
    colours, sizes and wavy lines. A link calls `on_link`, or opens as a URL.
    """

    def __init__(
        self,
        markup: str = "",
        on_link: Callable[[str], None] | None = None,
        *,
        align: str = "left",
    ) -> None:
        super().__init__(kind="RichText")
        self.on_link = on_link
        self._spans: list[Span] = []
        put_text(self.id, "markup", markup)
        put_text(self.id, "align", align)
        lib.fin_rich_links(self.id, 1)
        if type(self) is RichText:
            no_calls(self.id)

    @property
    def markup(self) -> str:
        """Empty when the text is of spans."""
        return get_text(self.id, "markup")

    @markup.setter
    def markup(self, value: str) -> None:
        self._spans = []
        put_text(self.id, "markup", value)

    @property
    def spans(self) -> list[Span]:
        """Those of `set_spans`. (To change one, set them all again.)"""
        return list(self._spans)

    def set_spans(self, spans: list[Span]) -> None:
        """In place of the markup."""
        self._spans = list(spans)
        lib.fin_rich_clear(self.id)
        for s in spans:
            lib.fin_rich_add(
                self.id,
                s.text.encode(),
                s.look(),
                s.color & 0xFFFFFFFF,
                s.background & 0xFFFFFFFF,
                s.underline_color & 0xFFFFFFFF,
                s.size,
                s.family.encode(),
                s.link.encode(),
            )

    @property
    def text(self) -> str:
        """All of it, without how it looks."""
        return ffi.string(lib.fin_rich_text(self.id)).decode()

    @property
    def align(self) -> str:
        return get_text(self.id, "align")

    @align.setter
    def align(self, value: str) -> None:
        put_text(self.id, "align", value)

    def follow(self, link: str) -> None:
        """As the user does it."""
        on_link = self.on_link
        if on_link is not None:
            on_link(link)
        else:
            open_url(link)

    def told(self, what: int, a: float, b: float, text: str) -> None:
        if what == lib.FIN_TOLD_LINK:
            self.follow(text)
