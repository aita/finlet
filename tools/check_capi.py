"""Keep python/finlet_build.py's cdef the same as the part of capi/finlet.h between its marks.

    python tools/check_capi.py           # exits 1 when they differ
    python tools/check_capi.py --write   # writes the header's into the build file

cffi and Snakehead read the declarations as a literal, so they cannot include the header.
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "capi" / "finlet.h"
BUILD = ROOT / "python" / "finlet_build.py"
OPEN, CLOSE = 'cdef("""\n', '""")\n'


def main() -> int:
    header = HEADER.read_text(encoding="utf-8")
    cdef = header.split("/* cdef begin */\n", 1)[1].split("/* cdef end */", 1)[0].strip() + "\n"
    build = BUILD.read_text(encoding="utf-8")
    before, rest = build.split(OPEN, 1)
    old, after = rest.split(CLOSE, 1)
    if old == cdef:
        print("finlet_build.py has the declarations of finlet.h")
        return 0
    if "--write" in sys.argv[1:]:
        BUILD.write_text(before + OPEN + cdef + CLOSE + after, encoding="utf-8", newline="\n")
        print("written")
        return 0
    print("python/finlet_build.py differs from capi/finlet.h: run tools/check_capi.py --write")
    return 1


if __name__ == "__main__":
    sys.exit(main())
