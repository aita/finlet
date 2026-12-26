"""The program: its windows, the loop, timers and what the system offers (files, the clipboard)."""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

from finlet.control import Control, Panel, Root, controls, forget_names, name_index, shortcuts
from finlet.motion import clear_motions

RENDERERS: Final = ("automatic", "opengl", "direct3d11", "vulkan")


class Window:
    """A window. What it shows goes into `root`, which fills it."""

    def __init__(self, number: int, title: str) -> None:
        self.number = number
        self.root = Root()
        self.on_close: Callable[[], bool] | None = None
        """The user asks to close it: True keeps it open (to ask first; then call `close`)."""
        self.on_closed: Callable[[], None] | None = None
        self._title = title
        windows[number] = self
        self.root.show_in(number)

    @property
    def title(self) -> str:
        return self._title

    @title.setter
    def title(self, text: str) -> None:
        self._title = text
        lib.fin_window_title(self.number, text.encode())

    @property
    def is_open(self) -> bool:
        return self.number in windows

    @property
    def size(self) -> tuple[float, float]:
        s = lib.fin_window_size(self.number)
        w: float = s.x
        h: float = s.y
        return w, h

    @property
    def scale(self) -> float:
        """Pixels of the screen to one of Finlet's."""
        s: float = lib.fin_window_scale(self.number)
        return s

    def close(self) -> None:
        """Closes it, without asking. The main window ends the program."""
        lib.fin_window_close(self.number)

    def raise_up(self) -> None:
        """Brings it to the front, with the keyboard."""
        lib.fin_window_focus(self.number)

    def save_picture(self, path: str) -> bool:
        """What it shows now, as a PNG file."""
        ok: int = lib.fin_window_save_picture(self.number, path.encode())
        return ok != 0


windows: dict[int, Window] = {}


class Timer:
    """Calls something after a time, once or again and again, until `stop`."""

    def __init__(self, seconds: float, action: Callable[[], None], repeat: bool) -> None:
        self.seconds = seconds
        self.action = action
        self.repeat = repeat
        self.due = now() + seconds

    def stop(self) -> None:
        if self in _timers:
            _timers.remove(self)


_timers: list[Timer] = []


class FrameCall:
    """What `before_frames` calls, until `stop`."""

    def __init__(self, action: Callable[[], None]) -> None:
        self.action = action

    def stop(self) -> None:
        if self in _frames:
            _frames.remove(self)


_frames: list[FrameCall] = []
hooks: list[Callable[[], None]] = []  # Finlet's own, before the program's
left_hooks: list[Callable[[int], None]] = []  # the user turned from a window
closed_hooks: list[Callable[[int], None]] = []  # a window is gone
end_hooks: list[Callable[[], None]] = []  # the program is over: what is kept of it goes


def now() -> float:
    """Seconds, on a clock that only goes forward."""
    t: float = lib.fin_now()
    return t


def after(seconds: float, action: Callable[[], None]) -> Timer:
    t = Timer(seconds, action, False)
    _timers.append(t)
    return t


def every(seconds: float, action: Callable[[], None]) -> Timer:
    t = Timer(seconds, action, True)
    _timers.append(t)
    return t


def before_frames(action: Callable[[], None]) -> FrameCall:
    """Calls it before each frame is laid out and drawn: to keep what is shown up to date."""
    f = FrameCall(action)
    _frames.append(f)
    return f


def animate() -> None:
    """Asks for one more frame, though nothing happens: something moves."""
    lib.fin_animate()


def next_timer() -> float:
    """Seconds until a timer is due; -1.0: there is none."""
    if not _timers:
        return -1.0
    due = min(t.due for t in _timers)
    return max(0.0, due - now())


def run_timers() -> None:
    time = now()
    for t in list(_timers):
        if t.due > time or t not in _timers:
            continue
        if t.repeat:
            t.due = max(t.due + t.seconds, time)
        else:
            _timers.remove(t)
        t.action()


class App:
    """The program, with its main window. One at a time; it comes before any control."""

    def __init__(
        self,
        title: str = "Finlet",
        width: float = 960.0,
        height: float = 640.0,
        *,
        renderer: str = "automatic",
    ) -> None:
        connect()
        kind = 0
        for i in range(len(RENDERERS)):
            if RENDERERS[i] == renderer:
                kind = i
        if lib.fin_open(title.encode(), width, height, kind) == 0:
            raise RuntimeError(ffi.string(lib.fin_error()).decode())
        self.main = Window(0, title)
        use_backdrop()

    @property
    def root(self) -> Root:
        """Of the main window."""
        return self.main.root

    @property
    def renderer(self) -> str:
        """The graphics API that draws."""
        return ffi.string(lib.fin_renderer_name()).decode()

    @property
    def can_open_windows(self) -> bool:
        """Whether `open_window` can work: a browser has the page and nothing else."""
        can: int = lib.fin_can_open()
        return can != 0

    def open_window(
        self,
        title: str,
        width: float = 400.0,
        height: float = 300.0,
        *,
        x: float = 0.0,
        y: float = 0.0,
        parent: Window | None = None,
        resizable: bool = True,
        decorated: bool = True,
    ) -> Window:
        """Another window. With a parent it stays above it, and closes with it; x and y are
        then from the parent's corner."""
        flags = (0 if resizable else 1) | (0 if decorated else 2)
        n: int = lib.fin_window_open(
            title.encode(), x, y, width, height, parent.number if parent is not None else 0, flags
        )
        if n == 0:
            raise RuntimeError("the system made no window")
        return Window(n, title)

    def step(self, wait: float = -1.0) -> bool:
        """Waits for something to happen (at most `wait` seconds), deals with it and draws.
        False when the program has ended."""
        due = next_timer()
        if due >= 0.0 and (wait < 0.0 or due < wait):
            wait = due
        on: int = lib.fin_step(wait)
        return on != 0

    def run(self) -> None:
        """Runs until the main window is closed, or `quit`. In a browser it does not return, so
        nothing may be after it that a program needs there."""
        _running.append(self)
        lib.fin_run()  # (the loop itself, in a browser)
        _running.clear()
        while self.step():
            pass
        self.end()

    def quit(self) -> None:
        lib.fin_quit()

    def end(self) -> None:
        end()


_running: list[App] = []  # the one whose loop the browser has


class EngineApp:
    """The UI of a program that an engine runs. The engine has the loop, and its own places to
    show UI, which are the windows here: it opens and closes them, and gives their numbers."""

    def __init__(self) -> None:
        connect()

    def window(self, number: int) -> Window:
        """The one the engine calls `number`."""
        w = windows.get(number)
        if w is not None:
            return w
        if lib.fin_window_exists(number) == 0:
            raise ValueError("the engine has no such window")
        return Window(number, "")

    def end(self) -> None:
        end()


class TestApp:
    """A program without windows, for tests: `click`, `key`, `type` and `frame` stand for the
    user and the time. Its text is as wide as without any font."""

    def __init__(self, width: float = 400.0, height: float = 300.0) -> None:
        connect()
        if lib.fin_open_test(width, height, 1.0) == 0:
            raise RuntimeError("there is a program already")
        self.main = Window(0, "")
        self.time = 0.0

    @property
    def root(self) -> Root:
        return self.main.root

    def open_window(self, title: str, width: float = 400.0, height: float = 300.0) -> Window:
        n: int = lib.fin_window_open(title.encode(), 0.0, 0.0, width, height, 0, 0)
        return Window(n, title)

    def frame(self, seconds: float = 0.016) -> None:
        self.time += seconds
        lib.fin_test_frame(self.time)

    def screen(self, x: float, y: float, width: float, height: float) -> None:
        """From now on menus may be windows, on a screen that is there from the main window."""
        lib.fin_test_screen(x, y, width, height)

    def triangles(self, window: int = 0) -> int:
        n: int = lib.fin_test_triangles(window)
        return n

    def pointer(
        self,
        what: str,
        x: float,
        y: float,
        *,
        button: int = 1,
        window: int = 0,
        kind: int = 0,
        pressure: float = 1.0,
        mods: int = 0,
        wheel: float = 0.0,
    ) -> bool:
        """`what`: move, down, up, leave or wheel."""
        kinds = ("move", "down", "up", "leave", "wheel")
        e = ffi.new("fin_event *")
        e.kind = name_index(kinds, what, "pointer")
        e.window = window
        e.x = x
        e.y = y
        e.button = button if what in ("down", "up") else 0
        e.pointer_kind = kind
        e.pointer = 7 if kind != 0 else 0
        e.pressure = pressure
        e.delta_y = wheel
        e.mods = mods
        e.time = self.time
        taken: int = lib.fin_test_send(e)
        return taken != 0

    def click(self, x: float, y: float, *, button: int = 1, window: int = 0, mods: int = 0) -> None:
        self.pointer("move", x, y, window=window, mods=mods)
        self.pointer("down", x, y, button=button, window=window, mods=mods)
        self.pointer("up", x, y, button=button, window=window, mods=mods)
        self.frame()

    def click_on(self, control: Control, *, button: int = 1) -> None:
        self.frame()
        x, y, w, h = control.window_rect
        self.click(x + w * 0.5, y + h * 0.5, button=button, window=max(control.window, 0))

    def files(self, x: float, y: float, paths: list[str] | None = None, *, window: int = 0) -> bool:
        """The user drags files from outside to a place, and with `paths` lets go of them."""
        e = ffi.new("fin_event *")
        e.window = window
        e.x = x
        e.y = y
        e.time = self.time
        e.kind = lib.FIN_IN_FILES_OVER
        taken: int = lib.fin_test_send(e)
        if paths is not None:
            held = ffi.new("char[]", "\n".join(paths).encode())
            e.text = held
            e.kind = lib.FIN_IN_FILES_DROP
            taken = lib.fin_test_send(e)
        self.frame()
        return taken != 0

    def key(self, name: str, mods: int = 0, *, window: int = 0) -> bool:
        """Presses and lets go of a key ("enter", "a")."""
        e = ffi.new("fin_event *")
        e.window = window
        e.time = self.time
        e.mods = mods
        e.key = lib.fin_key(name.encode())
        if len(name) == 1:
            e.codepoint = ord(name)
        e.kind = lib.FIN_IN_KEY_DOWN
        taken: int = lib.fin_test_send(e)
        e.kind = lib.FIN_IN_KEY_UP
        lib.fin_test_send(e)
        self.frame()
        return taken != 0

    def type(self, text: str, *, composing: bool = False, cursor: int = 0) -> bool:
        """Text as typed, or as an input method composes it."""
        held = ffi.new("char[]", text.encode())
        e = ffi.new("fin_event *")
        e.kind = lib.FIN_IN_COMPOSITION if composing else lib.FIN_IN_TEXT
        e.text = held
        e.cursor = cursor
        e.time = self.time
        taken: int = lib.fin_test_send(e)
        self.frame()
        return taken != 0

    def end(self) -> None:
        end()


def end() -> None:
    """Ends the program; another may be made."""
    lib.fin_end()
    windows.clear()
    _timers.clear()
    _frames.clear()
    clear_motions()
    shortcuts.clear()
    for hook in end_hooks:
        hook()
    forget_names()


def connect() -> None:
    """Tells Finlet what to call."""
    lib.fin_callbacks(
        lib.finlet_event,
        lib.finlet_measure,
        lib.finlet_arrange,
        lib.finlet_draw,
        lib.finlet_has_point,
        lib.finlet_destroyed,
        lib.finlet_shortcut,
        lib.finlet_app,
    )
    lib.fin_widget_callback(lib.finlet_told)
    lib.fin_motion_callback(lib.finlet_moved)
    lib.fin_menu_callback(lib.finlet_menu)
    lib.fin_list_callback(lib.finlet_ask_row, lib.finlet_draw_row)


@ffi.def_extern()
def finlet_app(what: int, window: int) -> int:
    if what == lib.FIN_APP_FRAME:
        run_timers()
        if _wait_for_file:
            _browsed()
        for hook in hooks:
            hook()
        for f in list(_frames):
            f.action()
        return 0
    if what == lib.FIN_APP_STEP:
        app = _running[0]
        if app.step():
            return 1
        app.end()
        return 0
    if what == lib.FIN_APP_LEFT:
        for left in left_hooks:
            left(window)
    if what == lib.FIN_APP_CLOSED:
        for closed in closed_hooks:
            closed(window)
    w = windows.get(window)
    if w is None or what == lib.FIN_APP_LEFT:
        return 0
    if what == lib.FIN_APP_CLOSE:
        ask = w.on_close
        return 1 if ask is not None and ask() else 0
    windows.pop(window, None)
    w.root.destroy()
    gone = w.on_closed
    if gone is not None:
        gone()
    return 0


# ---- the system ----


def _ask(what: int, title: str, folder: str, filters: str, window: Window | None) -> list[str]:
    n = window.number if window is not None else 0
    p = lib.fin_ask_open(n, what, title.encode(), folder.encode(), filters.encode())
    if p == ffi.NULL:
        return []
    return ffi.string(p).decode().split("\n")


def ask_open_file(
    title: str = "", filters: str = "", window: Window | None = None, folder: str = ""
) -> str | None:
    """Asks the user for a file. `filters`: "Pictures|*.png;*.jpg|All files|*.*". `folder`: where to
    start; without one the system goes where the user was last."""
    paths = _ask(lib.FIN_ASK_FILE, title, folder, filters, window)
    return paths[0] if len(paths) > 0 else None


def ask_open_files(
    title: str = "", filters: str = "", window: Window | None = None, folder: str = ""
) -> list[str]:
    """The same for one file or more. Empty: the user gave up."""
    return _ask(lib.FIN_ASK_FILES, title, folder, filters, window)


def ask_folder(title: str = "", window: Window | None = None, folder: str = "") -> str | None:
    """Asks the user for a folder. A browser has none to give: None."""
    paths = _ask(lib.FIN_ASK_FOLDER, title, folder, "", window)
    return paths[0] if len(paths) > 0 else None


def ask_save_file(
    title: str = "",
    name: str = "",
    extension: str = "",
    filters: str = "",
    window: Window | None = None,
    folder: str = "",
) -> str | None:
    """Asks the user where to save. A name without an extension gets `extension`."""
    n = window.number if window is not None else 0
    p = lib.fin_ask_save(
        n, title.encode(), folder.encode(), name.encode(), extension.encode(), filters.encode()
    )
    if p == ffi.NULL:
        return None
    return ffi.string(p).decode()


_wait_for_file: list[Callable[[list[str]], None]] = []  # what to call when the user has chosen


def _browsed() -> None:
    p = lib.fin_browsed()
    if p == ffi.NULL:
        return
    paths = ffi.string(p).decode().split("\n")
    done = _wait_for_file[0]
    _wait_for_file.clear()
    done(paths)


def _browse(done: Callable[[list[str]], None], filters: str, several: bool) -> bool:
    """Whether there is a browser that asks."""
    names: list[str] = []
    for i, part in enumerate(filters.split("|")):
        if i % 2 == 1:
            names.extend(part.split(";"))
    accept = "" if "*.*" in names or "*" in names else ",".join(n.replace("*", "") for n in names)
    if lib.fin_browse(accept.encode(), 1 if several else 0) == 0:
        return False
    _wait_for_file.clear()
    _wait_for_file.append(done)
    return True


def open_file(
    done: Callable[[str], None],
    title: str = "",
    filters: str = "",
    window: Window | None = None,
    folder: str = "",
) -> None:
    """Asks the user for a file and calls `done` with its path. Works in a browser too, where that
    is a copy, and comes later. Nothing is called when the user gives up."""
    if _browse(lambda paths: done(paths[0]), filters, False):
        return
    path = ask_open_file(title, filters, window, folder)
    if path is not None:
        done(path)


def open_files(
    done: Callable[[list[str]], None],
    title: str = "",
    filters: str = "",
    window: Window | None = None,
    folder: str = "",
) -> None:
    """`open_file` for one file or more."""
    if _browse(done, filters, True):
        return
    paths = ask_open_files(title, filters, window, folder)
    if len(paths) > 0:
        done(paths)


def save_file(
    write: Callable[[str], None],
    title: str = "",
    name: str = "untitled",
    extension: str = "",
    filters: str = "",
    window: Window | None = None,
    folder: str = "",
) -> None:
    """Asks the user where to save, and calls `write` with the path, which writes the file. In a
    browser that is a path of the program's own, and the browser downloads what is there then."""
    if lib.fin_in_browser() != 0:
        path = "/" + (name if "." in name or not extension else name + "." + extension)
        write(path)
        lib.fin_download(path.encode())
        return
    chosen = ask_save_file(title, name, extension, filters, window, folder)
    if chosen is not None:
        write(chosen)


def open_url(url: str) -> bool:
    ok: int = lib.fin_open_url(url.encode())
    return ok != 0


def copy_text(text: str) -> None:
    """Puts it on the clipboard."""
    lib.fin_copy(text.encode())


def load_font(path: str, family: str = "", face: int = 0) -> int:
    """A font file, by its number; with a family, themes find it by that name."""
    n: int = lib.fin_font_load(path.encode(), face)
    if n == 0:
        raise ValueError(f"no font that Finlet can read: {path}")
    return _named(n, family)


def decode_font(file: bytes, family: str = "", face: int = 0) -> int:
    """`load_font` of a font file's bytes, which the program has read (out of its own archive, or
    with its engine's loader)."""
    n: int = lib.fin_font_decode(file, len(file), face)
    if n == 0:
        raise ValueError("no font that Finlet can read")
    return _named(n, family)


def _named(n: int, family: str) -> int:
    if family:
        lib.fin_font_family(family.encode(), n)
    return n


# ---- themes ----


LOOKS: Final = ("tide", "slate", "coral")


def default_theme(light: bool = False, look: str = "tide") -> int:
    """A theme that comes with Finlet. `look`: "tide", "slate" (small and square, as on
    desktop systems) or "coral" (round and roomy, after Material Design)."""
    n: int = lib.fin_theme_default(1 if light else 0, name_index(LOOKS, look, "look"))
    return n


def parse_theme(json: str, base: int = 0) -> int:
    """A theme from JSON text (docs/python.md), over another."""
    n: int = lib.fin_theme_parse(json.encode(), base)
    if n == 0:
        raise ValueError(ffi.string(lib.fin_error()).decode())
    return n


def set_theme(theme: int) -> None:
    """The program's theme."""
    if lib.fin_set_theme(0, theme) == 0:
        raise ValueError("no such theme")
    use_backdrop()


def use_backdrop() -> None:
    """The windows behind everything: the colour of the theme's panels."""
    p = Panel()
    lib.fin_window_clear_color(p.style_color("background", 0x000000FF) | 255)
    p.destroy()


def focused(window: Window | None = None) -> Control | None:
    n: int = lib.fin_focused(window.number if window is not None else 0)
    return controls.get(n)
