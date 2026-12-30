"""The game's shaders as its disc has them, and Direct3D's linking of a vertex to a pixel shader.

All shaders are in one file of the disc, Shaders_F.shader_bundle, with names. A pixel shader reaches
the GPU unchanged. A vertex shader is patched by Direct3D when it is first used with a vertex layout
and a pixel shader: the vertex fetches get the layout's formats and offsets, outputs that the pixel
shader does not read become empty instructions, and the others move to the pixel shader's inputs.
link() does the second half; the first is copied from a shader that was seen with the layout.
Checked against shaders seen in play: 205 of 207 pairs come out identical, the two others are debug
lines.
"""
import collections
import re
import struct

import xxhash

BASE = 0x18  # offsets in the bundle's table count from here
TABLES = ((0x44, 0xB3), (0x2D25C, 0x2D0))  # vertex, pixel: place and number of entries
INSTRUCTION = 12
EMPTY = struct.pack(">3I", 0xC8000000, 0, 0x02000000)
STORE_HEADER = b"XESH\x20\x20\x12\x19"  # first bytes of the Metal driver's shader store

Shader = collections.namedtuple(
    "Shader", "pixel name code program context interpolators exports samplers"
)
# program, context: SQ_PROGRAM_CNTL and SQ_CONTEXT_MISC as Direct3D sets them for the shader
# interpolators: [(usage, usage index, register)]; exports: the instructions that write each
# samplers: {slot: name}


def digest(code):
    return xxhash.xxh3_64_intdigest(code)


def words(code, at):
    return struct.unpack_from(">3I", code, at)


def text(data, at):
    return data[at:data.index(b"\0", at)].decode()


def read_samplers(data, table):
    """{slot: name} out of a Direct3D constant table."""
    start = table + 4
    _, _, _, count, first, _, _ = struct.unpack_from(">7I", data, start)
    result = {}
    for i in range(count):
        name, kind, slot = struct.unpack_from(">IHH", data, start + first + 20 * i)
        if kind == 3:
            result[slot] = text(data, start + name)
    return result


def read_shader(data, at, name):
    flags, virtual, _, _, constants, _, place = struct.unpack_from(">7I", data, at)
    header = struct.unpack_from(f">{(virtual - place) // 4}I", data, at + place)
    pixel = not flags & 1
    count = header[5] >> 5 & 31
    code = data[at + virtual + header[0]:at + virtual + header[0] + header[1]]
    exports = []
    if pixel:
        entries = header[8:8 + count]
    else:
        first = 10 + header[7]  # the vertex elements come before
        entries = header[first:first + count]
        numbers = header[first + count:]
        for entry in entries:
            instructions = []
            for number in numbers[entry >> 16:]:
                instructions.append(number & 0xFFF)
                if number & 0x1000:
                    break
            exports.append(instructions)
    interpolators = [(entry >> 4 & 15, entry & 15, entry >> 8 & 15) for entry in entries]
    samplers = read_samplers(data, at + constants) if constants else {}
    return Shader(pixel, name, code, header[2], header[3], interpolators, exports, samplers)


def read_bundle(path):
    with open(path, "rb") as file:
        data = file.read()
    result = []
    for table, count in TABLES:
        for i in range(count):
            _, name, _, at, _ = struct.unpack_from(">5I", data, BASE + table + 20 * i)
            result.append(read_shader(data, at + BASE, text(data, name + BASE)))
    return result


def vertex_fetches(code):
    """Places of the fetches of vertex data in a shader as the disc has it: no format, no stride."""
    result = []
    for at in range(0, len(code), INSTRUCTION):
        first, second, third = words(code, at)
        fetch_constant = (first >> 20 & 31) * 3 + (first >> 25 & 3)
        if not first & 31 and fetch_constant == 95 and not second >> 16 & 63 and not third & 255:
            result.append(at)
    return result


def apply_layout(shader, original, patched):
    """The vertex shader's code with the vertex layout of another one, given before and after."""
    here, there = vertex_fetches(shader.code), vertex_fetches(original)
    if len(here) != len(there):
        return None
    code = bytearray(shader.code)
    for at, other in zip(here, there):
        mixed = (a ^ b ^ c for a, b, c in
                 zip(words(shader.code, at), words(original, other), words(patched, other)))
        struct.pack_into(">3I", code, at, *mixed)
    return bytes(code)


def link(code, vertex, pixel):
    """`code`, the vertex shader with its layout, as Direct3D patches it for the pixel shader."""
    result = bytearray(code)
    inputs = {(usage, index): register for usage, index, register in pixel.interpolators}
    for (usage, index, register), instructions in zip(vertex.interpolators, vertex.exports):
        wanted = inputs.get((usage, index))
        for number in instructions:
            at = number * INSTRUCTION
            if wanted is None:
                result[at:at + INSTRUCTION] = EMPTY
            elif wanted != register:
                first = struct.unpack_from(">I", result, at)[0]
                struct.pack_into(">I", result, at, first & ~63 | wanted)
    return bytes(result)


def read_store(path):
    """{hash: (is pixel, code)} of a shader store, the driver's or the Linux runtime's."""
    with open(path, "rb") as file:
        data = file.read()
    result = {}
    at = 8
    while at + 12 <= len(data):
        value, count = struct.unpack_from("<QI", data, at)
        code = data[at + 12:at + 12 + (count & 0x7FFFFFFF) * 4]
        if digest(code) != value:
            break
        result[value] = (bool(count >> 31), code)
        at += 12 + len(code)
    return result


def write_store(path, shaders):
    with open(path, "wb") as file:
        file.write(STORE_HEADER)
        for value, (pixel, code) in sorted(shaders.items()):
            file.write(struct.pack("<QI", value, len(code) // 4 | pixel << 31) + code)


NAME_PARTS = re.compile(
    r"pl[0-4]|sh0?[0-3]|lod[0-2]|deform|dirt|dull|flatnormal|flat|nosnow|snow|water|nospec|notran"
    r"|nodirt|[1-4]spec|near|_|eyegloss|hair|simple|reflection|lights|8$"
)


def family(name):
    """The name without the parts that tell variants of one material apart."""
    return NAME_PARTS.sub("", name)


def variant(name):
    return set(NAME_PARTS.findall(name)) - {"_"}
