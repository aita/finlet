"""Builds a program for a browser: a folder with a page, to put on any web server.

    python tools/build_web.py python/samples/gallery.py -o out [--serve 8000]

Emscripten's em++ and Snakehead's `snakehead` have to be on PATH (or --snakehead PATH), and
Finlet's library built for the browser before:

    emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release -DFINLET_TESTS=OFF
    cmake --build build/web --target finlet_c

The program's snakehead.build names that library: ffi_library("finlet_c", ..., web="...").
"""

import argparse
import functools
import html
import http.server
import os
import pathlib
import shutil
import subprocess
import sys

LINK = "-sENVIRONMENT=web -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2"

PAGE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<style>
html, body {{ margin: 0; height: 100%; overflow: hidden; background: #1e1f22; }}
#canvas {{ position: fixed; inset: 0; width: 100%; height: 100%; display: block; }}
</style>
</head>
<body>
<canvas id="canvas"></canvas>
<script src="{program}.js"></script>
</body>
</html>
"""


def main() -> int:
    parser = argparse.ArgumentParser(description="Builds a program for a browser.")
    parser.add_argument("program", type=pathlib.Path, help="the program's main file")
    parser.add_argument("-o", "--out", type=pathlib.Path, required=True, help="the page's folder")
    parser.add_argument("--snakehead", default="snakehead", help="the compiler")
    parser.add_argument("--build", type=pathlib.Path, help="for what it builds (OUT/../web-build)")
    parser.add_argument("--debug", action="store_true", help="not optimised")
    parser.add_argument("--serve", type=int, metavar="PORT", help="then shows it on this computer")
    args = parser.parse_args()

    out = args.out.resolve()
    build = (args.build or out.parent / "web-build").resolve()
    flags = " ".join(f for f in (LINK, os.environ.get("SNAKEHEAD_LINK_FLAGS", "")) if f)
    command = [args.snakehead, "build", args.program.name, "--cc", "wasm", "-o", str(build)]
    if not args.debug:
        command += ["--release", "--no-debug"]
    done = subprocess.run(
        command, cwd=args.program.resolve().parent, env=os.environ | {"SNAKEHEAD_LINK_FLAGS": flags}
    )
    if done.returncode != 0:
        return done.returncode

    name = args.program.stem
    made = build / ("wasm-dev" if args.debug else "wasm-release")
    out.mkdir(parents=True, exist_ok=True)
    for end in (".js", ".wasm"):
        shutil.copyfile(made / (name + end), out / (name + end))
    page = PAGE.format(title=html.escape(name), program=html.escape(name))
    (out / "index.html").write_text(page, encoding="utf-8")
    print(f"{out / 'index.html'}")

    if args.serve is not None:
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(out))
        with http.server.ThreadingHTTPServer(("127.0.0.1", args.serve), handler) as server:
            print(f"http://127.0.0.1:{args.serve}/ (Ctrl+C ends it)", flush=True)
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
