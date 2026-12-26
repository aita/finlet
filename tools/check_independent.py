"""Check that finlet/ depends on nothing outside it.

- C++ files include finlet's own headers (``"finlet/..."``, from ``include/``) and files
  beside them, never anything of Snakehead nor a path that climbs out with
  ``..``. The core (``include/``, ``src/``, ``tests/``) includes nothing else but the
  C++ standard library, and ``<finlet_config.hpp>``, the header a program gives a build to
  inject its own types (types.hpp). What a system or a graphics API needs is included in
  ``backends/``, by the tests of those and by ``sdl3.hpp`` (SYSTEM_FILES); the libraries that
  Finlet carries are in ``third_party/``.
- Python files import nothing of Snakehead (also not by ``importlib``).
- CMake files name no path above finlet/.

    python tools/check_independent.py

Exits 1 and lists the offending lines when something reaches outside.
"""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')
FOREIGN_NAMES = r"(?:snakehead)"
PY_IMPORT = re.compile(
    rf"^\s*(?:from\s+{FOREIGN_NAMES}\b|import\s+(?:.*[\s,])?{FOREIGN_NAMES}\b)"
    rf"|import_module\(\s*['\"]{FOREIGN_NAMES}\b|__import__\(\s*['\"]{FOREIGN_NAMES}\b"
)
CORE_DIRS = ("include", "src", "tests")
# The files there that belong to a system all the same.
SYSTEM_FILES = {
    "include/finlet/sdl3.hpp",
    "tests/desktop.hpp",
    "tests/test_app.cpp",
    "tests/test_platform_wayland.cpp",
    "tests/test_platform_win32.cpp",
    "tests/test_platform_x11.cpp",
    "tests/test_renderers.cpp",
    "tests/test_sdl3.cpp",
}
CPP_SUFFIXES = {
    ".hpp",
    ".h",
    ".hh",
    ".hxx",
    ".cpp",
    ".cc",
    ".cxx",
    ".c",
    ".inl",
    ".ipp",
    ".mm",
    ".m",
}
# The C++20 standard library and the C headers it carries (<cstdint>, not <stdint.h>).
STANDARD = set(
    """
algorithm any array atomic barrier bit bitset charconv chrono codecvt compare complex concepts
condition_variable coroutine deque exception execution expected filesystem format forward_list
fstream functional future initializer_list iomanip ios iosfwd iostream istream iterator latch
limits list locale map memory memory_resource mutex new numbers numeric optional ostream queue
random ranges ratio regex scoped_allocator semaphore set shared_mutex source_location span
sstream stack stdexcept stop_token streambuf string string_view syncstream system_error thread
tuple type_traits typeindex typeinfo unordered_map unordered_set utility valarray variant
vector version
cassert cctype cerrno cfenv cfloat cinttypes climits clocale cmath csetjmp csignal cstdarg
cstddef cstdint cstdio cstdlib cstring ctime cuchar cwchar cwctype
""".split()
)
CMAKE_UP = re.compile(r"\.\./|\.\.\\|\$\{CMAKE_SOURCE_DIR\}")
CONFIG = "finlet_config.hpp"  # the program's, found on its include path (types.hpp)
FOREIGN = ("snakehead/",)


def quoted_dirs(path: Path) -> list[Path]:
    """Where a quoted include of `path` may be: beside it, in include/ and in stb; for a test also
    in backends/ and capi/, for a sample in capi/."""
    dirs = [path.parent, ROOT / "include", ROOT / "third_party" / "stb"]
    if path.relative_to(ROOT).parts[0] == "tests":
        dirs += [ROOT / "tests", ROOT / "backends", ROOT / "capi"]
    if (ROOT / "samples") in path.parents:
        dirs.append(ROOT / "capi")
    return dirs


def check_cpp(path: Path, text: str) -> list[str]:
    bad = []
    for n, line in enumerate(text.splitlines(), 1):
        m = INCLUDE.match(line)
        if not m:
            continue
        kind, name = m.groups()
        where = f"{path.relative_to(ROOT)}:{n}: {line.strip()}"
        if ".." in Path(name).parts or name.startswith(FOREIGN):
            bad.append(where)
        elif kind == '"':
            if not any((d / name).exists() for d in quoted_dirs(path)):
                bad.append(f"{where} (not a file of finlet/)")
        elif (
            path.relative_to(ROOT).parts[0] in CORE_DIRS
            and path.relative_to(ROOT).as_posix() not in SYSTEM_FILES
            and name not in STANDARD
            and name != CONFIG
        ):
            bad.append(f"{where} (the core uses only the C++ standard library)")
    return bad


def check_lines(path: Path, text: str, pattern: re.Pattern[str]) -> list[str]:
    return [
        f"{path.relative_to(ROOT)}:{n}: {line.strip()}"
        for n, line in enumerate(text.splitlines(), 1)
        if pattern.search(line)
    ]


def main() -> int:
    bad: list[str] = []
    for path in sorted(ROOT.rglob("*")):
        if not path.is_file() or "build" in path.relative_to(ROOT).parts:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        if path.suffix in CPP_SUFFIXES:
            bad += check_cpp(path, text)
        elif path.suffix in {".py", ".pyi"}:
            bad += check_lines(path, text, PY_IMPORT)
        elif path.name == "CMakeLists.txt" or path.suffix == ".cmake":
            bad += check_lines(path, text, CMAKE_UP)
    for line in bad:
        print(line)
    if bad:
        print(f"finlet/ reaches outside itself in {len(bad)} place(s)")
        return 1
    print("finlet/ is self-contained")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
