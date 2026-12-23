"""Compiles the Vulkan shaders into ../src/vulkan_shaders.hpp.

Run it after changing a shader; the result is committed, so that a build needs no shader
compiler. It takes glslc from the PATH or from the Vulkan SDK (VULKAN_SDK).
"""

import os
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main() -> None:
    sdk = os.environ.get("VULKAN_SDK", "")
    glslc = shutil.which("glslc") or shutil.which("glslc", path=str(Path(sdk) / "Bin"))
    if not glslc:
        raise SystemExit("glslc not found")
    lines = [
        "/* Made by ../shaders/compile.py: do not edit. */",
        "#ifndef FINLET_RENDERERS_VULKAN_SHADERS_HPP",
        "#define FINLET_RENDERERS_VULKAN_SHADERS_HPP",
        "",
        "#include <cstdint>",
        "",
        "namespace finlet::render {",
    ]
    with tempfile.TemporaryDirectory() as folder:
        for source, name in (("finlet.vert", "vertex_spirv"), ("finlet.frag", "fragment_spirv")):
            out = Path(folder) / source
            subprocess.run(
                [glslc, "-O", "--target-env=vulkan1.0", str(HERE / source), "-o", str(out)],
                check=True,
            )
            data = out.read_bytes()
            words = struct.unpack(f"<{len(data) // 4}I", data)
            lines += ["", f"inline constexpr std::uint32_t {name}[] = {{"]
            for i in range(0, len(words), 8):
                lines.append("    " + ", ".join(f"0x{w:08x}" for w in words[i : i + 8]) + ",")
            lines.append("};")
    lines += ["", "}  // namespace finlet::render", "", "#endif", ""]
    (HERE.parent / "src" / "vulkan_shaders.hpp").write_text(
        "\n".join(lines), encoding="utf-8", newline="\n"
    )


if __name__ == "__main__":
    main()
