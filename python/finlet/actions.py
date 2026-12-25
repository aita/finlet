"""What the user can do, said once: actions for menus, buttons and keys, and the steps to undo."""

from collections.abc import Callable

from finlet.app import end_hooks, hooks
from finlet.control import Control, Shortcut
from finlet.popup import MenuItem, shortcut_text
from finlet.widgets import Button


class Action(MenuItem):
    """One thing the user can do, wherever it shows. It is a MenuItem, so it goes into any menu;
    `button` makes buttons of it, and `listen` its keys where no MenuBar has it.

    `enabled` and `checked` are the program's to set. With `enabled_when`, `checked_when` or
    `text_when` they are asked for instead: before each frame, when a menu opens and when it runs.
    """

    def __init__(
        self,
        text: str,
        on_press: Callable[[], None] | None = None,
        *,
        shortcut: str = "",
        checked: bool = False,
        enabled: bool = True,
        enabled_when: Callable[[], bool] | None = None,
        checked_when: Callable[[], bool] | None = None,
        text_when: Callable[[], str] | None = None,
    ) -> None:
        super().__init__(text, on_press, shortcut=shortcut, checked=checked, enabled=enabled)
        self.enabled_when = enabled_when
        self.checked_when = checked_when
        self.text_when = text_when

    def refresh(self) -> None:
        enabled_when = self.enabled_when
        if enabled_when is not None:
            self.enabled = enabled_when()
        checked_when = self.checked_when
        if checked_when is not None:
            self.checked = checked_when()
        text_when = self.text_when
        if text_when is not None:
            self.text = text_when()

    def button(self, button: Button | None = None) -> Button:
        """A button that does it, and shows whether it can be done and whether it is on. Of one
        that is given (a PictureButton), the look stays; it gets the text as its tooltip."""
        b = button if button is not None else Button(self.text)
        b.on_press = _runner(self)
        f = _Follower(self, b, button is None, not b.tooltip)
        _followers.append(f)
        f.follow()
        return b

    def listen(self, keys: str = "", owner: Control | None = None) -> Shortcut:
        """Its keys, or others, do it until the shortcut's `remove`; with an owner, only in the
        owner's window. (A MenuBar does this for what is in it.)"""
        return Shortcut(keys if keys else self.shortcut, _runner(self), owner=owner)


def _runner(action: Action) -> Callable[[], None]:
    def run() -> None:
        action.run()

    return run


class _Follower:
    """A button that shows an action."""

    def __init__(self, action: Action, button: Button, text: bool, tip: bool) -> None:
        self.action = action
        self.button = button
        self.text = text
        self.tip = tip

    def follow(self) -> None:
        a = self.action
        b = self.button
        a.refresh()
        if b.disabled == a.enabled:
            b.disabled = not a.enabled
        if b.checked != a.checked:
            b.checked = a.checked
        if self.text:
            b.text = a.text
        if self.tip and a.shortcut:
            b.tooltip = f"{a.text} ({shortcut_text(a.shortcut)})"
        elif self.tip and not self.text:
            b.tooltip = a.text


_followers: list[_Follower] = []


def _follow() -> None:
    gone = False
    for f in list(_followers):
        if f.button.alive:
            f.follow()
        else:
            gone = True
    if gone:
        _followers[:] = [f for f in _followers if f.button.alive]


def _ended() -> None:
    _followers.clear()


hooks.append(_follow)
end_hooks.append(_ended)


class _Part:
    def __init__(self, undo: Callable[[], None], redo: Callable[[], None]) -> None:
        self.undo = undo
        self.redo = redo


class _Step:
    def __init__(self, text: str, merge: str) -> None:
        self.text = text
        self.merge = merge
        self.parts: list[_Part] = []

    def undo(self) -> None:
        for i in range(len(self.parts)):
            part = self.parts[len(self.parts) - 1 - i]
            back = part.undo
            back()

    def redo(self) -> None:
        for part in self.parts:
            again = part.redo
            again()


class History:
    """What the user did, to undo and redo. A step is two functions: one takes it back, the other
    does it again. What these change in turn makes no new steps."""

    def __init__(self, limit: int = 100) -> None:
        if limit < 1:
            raise ValueError("a history keeps one step or more")
        self.limit = limit
        self.on_change: Callable[[], None] | None = None
        """After a step was added, undone or redone."""
        self._steps: list[_Step] = []
        self._at = 0  # how many of them are done
        self._saved = 0  # what `_at` was when it was saved; -1: no step leads there
        self._sealed = True
        self._busy = False
        self._group: _Step | None = None
        self._depth = 0

    def do(self, text: str, redo: Callable[[], None], undo: Callable[[], None]) -> None:
        """Does it, and keeps the step."""
        redo()
        self.add(text, undo, redo)

    def add(
        self, text: str, undo: Callable[[], None], redo: Callable[[], None], *, merge: str = ""
    ) -> None:
        """Keeps a step that was done already. Steps in a row with the same `merge` are one, until
        `seal`: a slider's `on_change` adds them, and its `on_edit_end` seals."""
        if self._busy:
            return
        group = self._group
        if group is not None:
            group.parts.append(_Part(undo, redo))
            return
        if merge and not self._sealed and self._at == len(self._steps) and self._at != self._saved:
            last = self._steps[self._at - 1]
            if last.merge == merge:
                last.parts[0].redo = redo
                self._changed()
                return
        step = _Step(text, merge)
        step.parts.append(_Part(undo, redo))
        self._put(step)

    def _put(self, step: _Step) -> None:
        if self._saved > self._at:
            self._saved = -1
        del self._steps[self._at :]
        self._steps.append(step)
        if len(self._steps) > self.limit:
            del self._steps[0]
            self._saved = max(self._saved - 1, -1)
        self._at = len(self._steps)
        self._sealed = False
        self._changed()

    def seal(self) -> None:
        """The next step is one of its own, whatever its `merge` is."""
        self._sealed = True

    def begin(self, text: str) -> None:
        """What is added until `end` is one step. They may be inside each other."""
        if self._busy:
            return
        if self._depth == 0:
            self._group = _Step(text, "")
        self._depth += 1

    def end(self) -> None:
        if self._busy:
            return
        if self._depth == 0:
            raise RuntimeError("an end without its begin")
        self._depth -= 1
        group = self._group
        if self._depth == 0 and group is not None:
            self._group = None
            if len(group.parts) > 0:
                self._put(group)

    @property
    def can_undo(self) -> bool:
        return self._at > 0 and self._depth == 0

    @property
    def can_redo(self) -> bool:
        return self._at < len(self._steps) and self._depth == 0

    @property
    def undo_text(self) -> str:
        """What `undo` would take back; "": nothing."""
        return self._steps[self._at - 1].text if self._at > 0 else ""

    @property
    def redo_text(self) -> str:
        return self._steps[self._at].text if self._at < len(self._steps) else ""

    def undo(self) -> None:
        if self._busy or not self.can_undo:
            return
        self._busy = True
        try:
            self._steps[self._at - 1].undo()
            self._at -= 1
        finally:
            self._busy = False
        self._sealed = True
        self._changed()

    def redo(self) -> None:
        if self._busy or not self.can_redo:
            return
        self._busy = True
        try:
            self._steps[self._at].redo()
            self._at += 1
        finally:
            self._busy = False
        self._sealed = True
        self._changed()

    def clear(self) -> None:
        """Forgets the steps: another document. It counts as saved."""
        self._steps.clear()
        self._at = 0
        self._saved = 0
        self._sealed = True
        self._group = None
        self._depth = 0
        self._changed()

    @property
    def modified(self) -> bool:
        """Whether something changed since `mark_saved`; undoing back to there counts as not."""
        return self._at != self._saved

    def mark_saved(self) -> None:
        self._saved = self._at
        self._changed()

    def undo_action(self, text: str = "Undo", shortcut: str = "ctrl+z") -> Action:
        """For a menu or a button: it says what it takes back, as in "Undo Paint"."""

        def says() -> str:
            return f"{text} {self.undo_text}" if self.undo_text else text

        return Action(
            text,
            self.undo,
            shortcut=shortcut,
            enabled_when=lambda: self.can_undo,
            text_when=says,
        )

    def redo_action(self, text: str = "Redo", shortcut: str = "ctrl+shift+z") -> Action:
        def says() -> str:
            return f"{text} {self.redo_text}" if self.redo_text else text

        return Action(
            text,
            self.redo,
            shortcut=shortcut,
            enabled_when=lambda: self.can_redo,
            text_when=says,
        )

    def _changed(self) -> None:
        on_change = self.on_change
        if on_change is not None:
            on_change()
