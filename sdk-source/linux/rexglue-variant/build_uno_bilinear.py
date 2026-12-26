#!/usr/bin/env python3
"""Rebuild and validate the game's Vulkan guest-only SDR variants."""
import pathlib
import re
import shutil
import struct
import subprocess
import tempfile

here = pathlib.Path(__file__).resolve().parent
shader_dir = here.parent / "sdk-rebuild-source/src/ui/shaders/vulkan_spirv"
stock = shader_dir / "guest_output_bilinear_dither_ps.h"
tools = here / "shader-tools/usr/bin"

def tool(name):
    local = tools / name
    return str(local) if local.is_file() else (shutil.which(name) or name)

def words_to_code(words):
    return "\n".join("    " + ", ".join(f"0x{w:08x}u" for w in words[i:i+8]) + ","
                     for i in range(0, len(words), 8))

def dither_words():
    # Read literal IEEE-754 bits from the pinned upstream module, not decimal
    # renderings of the 16x16 source dither table.
    body = stock.read_text().split("const uint32_t guest_output_bilinear_dither_ps[] = {", 1)[1]
    words = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", body)]
    constants, composites = {}, []
    off = 5
    while off < len(words):
        size, op = words[off] >> 16, words[off] & 65535
        assert size > 0 and off + size <= len(words)
        args = words[off+1:off+size]
        if op == 43 and len(args) == 3:  # OpConstant
            constants[args[1]] = args[2]
        if op == 44 and len(args) == 258:  # OpConstantComposite of 256 floats
            composites.append(args[2:])
        off += size
    assert len(composites) == 1
    values = [constants[x] for x in composites[0]]
    assert len(set(values)) == 256
    assert all(abs(struct.unpack("<f", struct.pack("<I", v))[0]) < 1/255 for v in values)
    return values

with tempfile.TemporaryDirectory() as tmpstr:
    tmp = pathlib.Path(tmpstr)
    (tmp/"uno_bilinear_dither_table.glsl").write_text(
        "const uint uno_dither_bits[256] = uint[256](\n" +
        words_to_code(dither_words()).rstrip(",") + "\n);\n")
    output = ["// Generated from deck-video-work/uno_bilinear.frag; do not edit."]
    for variant, define in [("bilinear", []), ("bilinear_dither", ["-DUNO_DITHER=1"])]:
        spv = tmp / (variant + ".spv")
        subprocess.run([tool("glslangValidator"), "-V", "--target-env", "vulkan1.0", "-Os",
                        "-I" + str(here), "-I" + str(tmp), *define,
                        "-o", str(spv), str(here/"uno_bilinear.frag")], check=True)
        subprocess.run([tool("spirv-val"), "--target-env", "vulkan1.0", str(spv)], check=True)
        data = spv.read_bytes()
        output.append("const uint32_t uno_guest_output_" + variant + "_ps[] = {\n" +
                      words_to_code(struct.unpack(f"<{len(data)//4}I", data)) + "\n};")
    (shader_dir / "uno_guest_output_bilinear_ps.h").write_text("\n".join(output) + "\n")
