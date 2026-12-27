"""Run the Python tests on an installed Finlet, such as a wheel in a virtual environment.

    python tools/test_wheel.py
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from importlib.util import find_spec
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    for name in ("finlet", "_finlet"):
        spec = find_spec(name)
        if spec is None or spec.origin is None:
            print(f"{name} is not installed for {sys.executable}")
            return 1
        if Path(spec.origin).is_relative_to(ROOT / "python"):
            print(f"{spec.origin} is the source tree's, not an installed one")
            return 1
        print(spec.origin)
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"} | {"PYTHONUTF8": "1"}
    failed = []
    tests = sorted((ROOT / "python/tests").glob("test_*.py"))
    for test in [*tests, ROOT / "python/tests/cpython_reload.py"]:
        print(f"== {test.name}", flush=True)
        with tempfile.TemporaryDirectory() as folder:
            if subprocess.run([sys.executable, "-B", str(test)], cwd=folder, env=env).returncode:
                failed.append(test.name)
    print(f"failed: {', '.join(failed)}" if failed else "all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
