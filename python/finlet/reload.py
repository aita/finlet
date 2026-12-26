"""Runs a program on CPython, and again each time that one of its files is saved:

    python -m finlet.reload [--also theme.json] program.py [its arguments]

The program needs no change. Its window stays open, and shows what the new code makes. The tab, the
scrolling and the like that the user chose stay as they were; the program's own values start anew.
Snakehead does not compile this module, and no other imports it.
"""

import gc
import importlib
import os
import sys
import time
import traceback
import types
from pathlib import Path

import finlet
from finlet import app as finlet_app
from finlet.app import App, Window, controls, shortcuts, windows
from finlet.bitmap import Bitmap
from finlet.control import Control, Scroll
from finlet.docks import DockSpace
from finlet.panes import Collapsing, InnerWindow, Split, Tabs
from finlet.popup import toast
from finlet.widgets import Button, Label

LOOK_EVERY = 0.2  # seconds between two looks at the files

type Path_ = tuple[tuple[str, int], ...]  # from the root: a type, and which of that type
type Stamp = tuple[int, int]


class Saved(BaseException):
    """A file was saved. It leaves the program's `run`, and its `finally`s are done."""


def view_of(c: Control) -> object:
    """What the user chose of how a control shows, or None. (Scrolling needs a layout first.)"""
    if isinstance(c, Tabs):
        return c.selected
    if isinstance(c, Collapsing):
        return c.is_open
    if isinstance(c, InnerWindow):
        return (*c.rect, c.folded)
    if isinstance(c, Split):
        return tuple(c.weights), tuple(c.sizes)
    if isinstance(c, DockSpace):
        return c.save_layout()
    return None


def give_view(c: Control, v: object, old: object) -> None:
    """`old`: as the program had made it, when the user changed it to `v`."""
    if isinstance(c, Tabs) and isinstance(v, int):
        c.choose(v)
    elif isinstance(c, Collapsing) and v != c.is_open:
        c.toggle()
    elif isinstance(c, InnerWindow) and isinstance(v, tuple) and isinstance(old, tuple):
        if v[:2] != old[:2]:
            c.options(x=v[0], y=v[1])
        if v[2] != old[2]:
            c.options(width=v[2])
        if v[4] != old[4]:
            c.fold(v[4])
        elif v[3] != old[3]:
            c.options(height=v[3])
    elif isinstance(c, Split) and isinstance(v, tuple) and len(v[0]) == len(c.weights):
        for i in range(len(v[0])):
            c.set_pane(i, v[0][i], v[1][i])
    elif isinstance(c, DockSpace) and isinstance(v, str):
        c.load_layout(v)


def tree(root: Control) -> dict[Path_, Control]:
    """The controls inside it, by where they are."""
    out: dict[Path_, Control] = {}

    def walk(c: Control, path: Path_) -> None:
        count: dict[str, int] = {}
        for k in list(c.children):
            name = type(k).__name__
            count[name] = count.get(name, 0) + 1
            at = (*path, (name, count[name]))
            out[at] = k
            walk(k, at)

    walk(root, ())
    return out


def report(e: Exception) -> str:
    """Its traceback, from the program's own part on."""
    at = e.__traceback__
    while at is not None and at.tb_frame.f_code.co_filename == __file__:
        at = at.tb_next
    text = "".join(traceback.format_exception(type(e), e, at))
    return "\n".join(x for x in text.splitlines() if x.strip(" ~^") or not x)


class Session:
    """A program that is run again and again. One at a time."""

    def __init__(self, program: Path, also: list[Path] | None = None) -> None:
        self.program = program.resolve()
        self.app: App | None = None  # the one window's, of whichever run
        self.over = False  # the user closed it
        self.fresh = False  # a run has made its controls, and not shown them
        self.stamps: dict[Path, Stamp] = {}
        self.also = [p.resolve() for p in also or []]
        self.made: dict[Path_, object] = {}  # the views as the program made them
        self.views: dict[
            Path_, tuple[object, object]
        ] = {}  # those that the user changed, and before
        self.scrolls: dict[Path_, tuple[float, float]] = {}

    # ---- the files ----

    def files(self) -> set[Path]:
        """The program's own: what it imported from its folder."""
        folder = self.program.parent
        own = Path(finlet.__file__).resolve().parent
        out = {self.program, *self.also, *self.stamps}
        for m in list(sys.modules.values()):
            name = getattr(m, "__file__", None)
            if name is None or not name.endswith(".py"):
                continue
            p = Path(name).resolve()
            inside = p.is_relative_to(folder) and not p.is_relative_to(own)
            if inside and "site-packages" not in p.parts:
                out.add(p)
        return out

    @staticmethod
    def stamp(p: Path) -> Stamp:
        try:
            s = p.stat()
        except OSError:  # (some editors put another file in its place)
            return (0, 0)
        return (s.st_mtime_ns, s.st_size)

    def remember(self) -> None:
        self.stamps = {p: self.stamp(p) for p in self.files()}

    def changed(self) -> bool:
        """Whether files were saved, and are written to the end. New code that Python cannot read
        is none: it says so, and the program goes on."""
        for p in self.files():
            self.stamps.setdefault(p, self.stamp(p))
        new = {p: s for p, old in self.stamps.items() if (s := self.stamp(p)) != old}
        if not new:
            return False
        for _ in range(20):
            time.sleep(0.03)
            again = {p: self.stamp(p) for p in new}
            if again == new and all(s != (0, 0) for s in new.values()):
                break
            new = again
        self.stamps.update(new)
        for p in new:
            if p.suffix != ".py" or not p.exists():
                continue
            try:
                compile(p.read_bytes(), str(p), "exec")
            except (SyntaxError, ValueError) as e:
                line = getattr(e, "lineno", None) or 0
                print(f"{p}:{line}: {e}", file=sys.stderr)
                if self.app is not None:
                    toast(f"{p.name}, line {line}: {getattr(e, 'msg', e)}", 6.0)
                return False
        return True

    # ---- what the user chose ----

    def take_views(self) -> None:
        main = windows.get(0)
        if main is None or self.fresh:
            return
        for path, c in tree(main.root).items():
            v = view_of(c)
            if v is not None and path in self.made:
                if v != self.made[path]:
                    self.views[path] = (v, self.made[path])
                else:
                    self.views.pop(path, None)
            if isinstance(c, Scroll):
                self.scrolls[path] = c.scroll

    def give_views(self) -> None:
        """Once the new controls are there, and before they show."""
        self.fresh = False
        main = windows.get(0)
        if main is None:
            return
        app = self.app
        if app is not None:
            App.step(app, 0.0)  # (they get their sizes)
        for path, c in tree(main.root).items():
            v = view_of(c)
            if v is not None:
                self.made[path] = v
        for path, (v, old) in self.views.items():
            c = tree(main.root).get(path)  # (a page may be filled when it is chosen)
            if c is not None:
                give_view(c, v, old)
        if app is not None and self.scrolls:
            App.step(app, 0.0)
        for path, c in tree(main.root).items():
            if isinstance(c, Scroll) and path in self.scrolls:
                c.scroll_to(*self.scrolls[path])

    # ---- the runs ----

    def clear(self) -> None:
        """Ends the program, but not its window."""
        for n, w in list(windows.items()):
            w.on_close = None
            w.on_closed = None
            if n != 0:
                w.close()
        for s in list(shortcuts.values()):
            s.remove()
        finlet_app._timers.clear()
        finlet_app._frames.clear()
        finlet_app._wait_for_file.clear()
        for c in list(controls.values()):
            if c.alive and c.parent is None:
                c.destroy()
        for hook in finlet_app.end_hooks:
            hook()
        windows.clear()
        folder = self.program.parent
        own = Path(finlet.__file__).resolve().parent
        for name, m in list(sys.modules.items()):
            at = getattr(m, "__file__", None)
            if at is None or name == "__main__":
                continue
            p = Path(at).resolve()
            if p in self.stamps and p.is_relative_to(folder) and not p.is_relative_to(own):
                del sys.modules[name]
        importlib.invalidate_caches()
        gc.collect()
        for (
            o
        ) in gc.get_objects():  # (its pictures; Finlet's own are made anew when they are needed)
            if isinstance(o, Bitmap) and o.id != 0:
                o.free()
        finlet.set_theme(finlet.default_theme())

    def once(self) -> None:
        """Runs the program until a file is saved (`Saved`) or it is over."""
        main = types.ModuleType("__main__")
        main.__file__ = str(self.program)
        sys.modules["__main__"] = main
        self.fresh = True
        exec(compile(self.program.read_bytes(), str(self.program), "exec"), main.__dict__)

    def run(self) -> None:
        """Until the user closes the window."""
        global _session
        _session = self
        finlet.App = finlet_app.App = LiveApp  # type: ignore[misc]
        first = True
        try:
            while not self.over:
                if not first and self.app is not None:
                    self.clear()
                first = False
                try:
                    self.remember()
                    self.once()
                    if not self.over and self.app is not None:
                        self.wait("The program ended without `app.run()`.", "")
                    elif self.app is None:
                        return
                except Saved:
                    continue
                except SystemExit:
                    break
                except Exception as e:
                    text = report(e)
                    print(text, file=sys.stderr)
                    self.wait(f"{type(e).__name__}: {e}", text)
        finally:
            finlet.App = finlet_app.App = App  # type: ignore[misc]
            _session = None
            if self.app is not None and not self.over:
                finlet_app.end()

    def wait(self, what: str, more: str) -> None:
        """Shows what went wrong until a file is saved."""
        for p in self.program.parent.glob("*.py"):  # (the one to correct may not be imported yet)
            self.stamps.setdefault(p, self.stamp(p))
        app = self.app
        if app is None:
            while not self.changed():
                time.sleep(LOOK_EVERY)
            return
        # A tree of its own: the program's may be half made.
        self.clear()
        self.fresh = False
        app.main = Window(0, app.main.title)
        text = Label(more, valign="top", wrap=True)
        page = finlet.VBox(gap=12.0).options(anchor="full", padding=16.0)
        page.add(
            Label(what, wrap=True),
            Label("It runs again when a file is saved."),
            Button("Copy", lambda: finlet.copy_text(more or what)).options(align_self="start"),
            Scroll(text).options(grow=1.0, basis=0.0),
        )
        app.root.add(page)
        while App.step(app, LOOK_EVERY):
            if self.changed():
                return
        self.over = True
        finlet_app.end()


_session: Session | None = None


class LiveApp(App):
    """The App of a program that `Session` runs: the first opens the window, the next ones take it.
    (Another size or renderer needs a new start.)"""

    def __init__(
        self,
        title: str = "Finlet",
        width: float = 960.0,
        height: float = 640.0,
        *,
        renderer: str = "automatic",
    ) -> None:
        s = _session
        if s is None or s.app is None:
            super().__init__(title, width, height, renderer=renderer)
        else:
            self.main = Window(0, title)
            self.main.title = title
            finlet_app.use_backdrop()
        if s is not None:
            s.app = self

    def step(self, wait: float = -1.0) -> bool:
        s = _session
        if s is None:
            return super().step(wait)
        if s.fresh:
            s.give_views()
        on = super().step(min(wait, LOOK_EVERY) if wait >= 0.0 else LOOK_EVERY)
        if on and s.changed():
            s.take_views()
            raise Saved
        return on

    def end(self) -> None:
        s = _session
        if s is not None:
            s.over = True
        super().end()


def main(arguments: list[str]) -> int:
    also: list[Path] = []
    while len(arguments) > 1 and arguments[0] == "--also":
        also.append(Path(arguments[1]))
        arguments = arguments[2:]
    if not arguments or not os.path.isfile(arguments[0]):
        print("python -m finlet.reload [--also file] program.py [arguments]", file=sys.stderr)
        return 2
    sys.argv = arguments
    sys.path.insert(0, str(Path(arguments[0]).resolve().parent))
    sys.dont_write_bytecode = (
        True  # (a file saved twice in a second would be read from the old one)
    )
    Session(Path(arguments[0]), also).run()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
