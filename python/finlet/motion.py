"""What moves by itself: Control.animate and Control.animate_with start it."""

from collections.abc import Callable
from typing import Final

from _finlet import ffi, lib

EASES: Final = ("linear", "in", "out", "in_out", "overshoot", "bounce", "spring")


class Animation:
    """Something that takes its time, until it is over or `stop`."""

    def __init__(
        self,
        control: int,
        what: int,
        step: Callable[[float], None] | None,
        on_done: Callable[[], None] | None,
    ) -> None:
        self.control = control
        self.what = what  # below 0: only the program's `step`
        self.step = step
        self.on_done = on_done
        self.number = 0

    @property
    def running(self) -> bool:
        return self.number in _running

    def stop(self) -> None:
        """What it moves stays as it is, and `on_done` is not called."""
        if self.running:
            _running.pop(self.number)
            lib.fin_motion_stop(self.number)

    def moved(self, way: float, over: bool) -> None:
        if over:
            _running.pop(self.number, None)
        step = self.step
        if step is not None and not over:
            step(way)
        on_done = self.on_done
        if on_done is not None and over:
            on_done()


_running: dict[int, Animation] = {}


def ease_number(name: str) -> int:
    for i in range(len(EASES)):
        if EASES[i] == name:
            return i
    raise ValueError(f"ease: {name!r} is none of {', '.join(list(EASES))}")


def start(
    animation: Animation,
    a: float,
    b: float,
    seconds: float,
    ease: str,
    delay: float,
    times: int,
    back: bool,
) -> Animation:
    how = ease_number(ease)
    if animation.what >= 0:  # (Finlet drops the one that it replaces)
        for other in list(_running.values()):
            if other.control == animation.control and other.what == animation.what:
                _running.pop(other.number)
    n: int = lib.fin_motion_start(
        animation.control,
        animation.what,
        a,
        b,
        seconds,
        how,
        delay,
        times,
        1 if back else 0,
    )
    animation.number = n
    if n != 0:
        _running[n] = animation
    return animation


def ease(name: str, t: float) -> float:
    """How far it is at `t`, from 0 to 1, of its time."""
    v: float = lib.fin_ease(ease_number(name), t)
    return v


def set_motion(on: bool) -> None:
    """Off: everything is at its end at once. It starts as the user has it in the system."""
    lib.fin_motion_allow(1 if on else 0)


def forget_motions(control: int) -> None:
    """The control is gone."""
    if len(_running) > 0:
        for a in list(_running.values()):
            if a.control == control:
                _running.pop(a.number)


def clear_motions() -> None:
    _running.clear()


@ffi.def_extern()
def finlet_moved(motion: int, way: float, over: int) -> None:
    a = _running.get(motion)
    if a is not None:
        a.moved(way, over != 0)
