#!/usr/bin/env python3
"""Makes the app's starting set of shaders and Metal pipelines, see README.md.

    make_seed.py --bundle Shaders_F.shader_bundle --tool BUILD/pipeline_seed --out FOLDER
                 --stores 'GLOB' --draws 'GLOB' [--phone-logs LOG...] [--check]

The recorded draws go in as they are. For every pixel shader of the game that no recorded draw used,
draws are made up from its relatives: the state (targets, blending, depth) of the recorded variants of
the same material, the texture formats that the same sampler had elsewhere, and the vertex shader that
Direct3D would link to it. A made-up draw that the game never makes costs a build at the first start
and nothing else: the driver looks pipelines up by their complete description.

--phone-logs says how much of what the phone built in play is in the set; --check hides each recorded
pair in turn and says how many of its pipelines the relatives alone would have given.
"""
import argparse
import collections
import difflib
import glob
import re
import struct
import subprocess
import tempfile
from pathlib import Path

import game_shaders as game

# A recorded draw, see Draw in metal_key.h.
RECORD = struct.Struct("<263I")
TYPE_AND_MASK, PASS = 6, 7
STATE = 10
REGISTERS = (
    0x2000, 0x2001, 0x2002, 0x2003, 0x2004, 0x2005, 0x2104, 0x2180, 0x2181, 0x2182, 0x2200,
    0x2201, 0x2202, 0x2204, 0x2205, 0x2208, 0x2209, 0x220A, 0x220B, 0x2284, 0x2285,
)
PROGRAM, CONTEXT, INTERPOLATOR = (STATE + REGISTERS.index(r) for r in (0x2180, 0x2181, 0x2182))
BLEND = STATE + REGISTERS.index(0x2201)
OF_THE_SHADERS = (PROGRAM, CONTEXT, INTERPOLATOR)
FETCH = STATE + len(REGISTERS)
GENERAL_ONLY = 0x8000
NO_BLENDING = 0x10001
PLAIN_TEXTURE = (2, 6, 0, 0x688, 0, 0)  # 8_8_8_8, unsigned
RELATIVES = 12  # recorded variants whose state is used for one shader
LAYOUTS = 4     # vertex layouts for one vertex shader

ENTRY = struct.Struct("<4Q")  # after the hash: vertex shader, modification, pixel shader, modification
ENTRY_SIZE = 972

Known = collections.namedtuple("Known", "vertex pixel draws")  # one pair, as named shaders


def split(value):
    return value & 0xFFFFFFFF, value >> 32


def shader_state(draw):
    """What of a draw does not come from its shaders and textures."""
    return draw[TYPE_AND_MASK:STATE] + tuple(
        draw[i] for i in range(STATE, FETCH) if i not in OF_THE_SHADERS
    )


def sampler_name(name):
    """A dented car has its textures twice; both are of one kind."""
    return name.replace("Undeformed", "").replace("Deformed", "")


class Relatives:
    def __init__(self, bundle, seen):
        self.vertex = collections.defaultdict(list)
        for shader in bundle:
            if not shader.pixel:
                self.vertex[shader.name].append(shader)
        self.pixel = collections.defaultdict(list)
        for shader in bundle:
            if shader.pixel:
                self.pixel[game.digest(shader.code)].append(shader)
        self.seen = seen
        self.origins = {}

    def origin(self, pair):
        """The named shaders that a linked pair was made from; several can have the same code."""
        if pair not in self.origins:
            self.origins[pair] = list(self.find_origin(*pair))
        return self.origins[pair]

    def find_origin(self, vertex, pixel):
        if vertex not in self.seen:
            return
        code = self.seen[vertex][1]
        for shaders in self.vertex.values():
            for shader in shaders:
                if len(shader.code) != len(code):
                    continue
                own = bytearray(shader.code)
                for at in game.vertex_fetches(shader.code):
                    own[at:at + game.INSTRUCTION] = code[at:at + game.INSTRUCTION]
                for other in self.pixel.get(pixel, ()):
                    if game.link(own, shader, other) == code:
                        yield shader, other

    def learn(self, pairs):
        self.seen_pairs = list(pairs)
        self.families = collections.defaultdict(list)
        self.layouts = collections.defaultdict(dict)
        self.textures = collections.defaultdict(collections.Counter)
        for pair, draws in pairs.items():
            for i, (vertex, pixel) in enumerate(self.origin(pair)):
                code = self.seen[pair[0]][1]
                layout = tuple(
                    tuple(a ^ b for a, b in zip(game.words(vertex.code, at), game.words(code, at)))
                    for at in game.vertex_fetches(vertex.code)
                )
                self.layouts[vertex.name][layout] = (vertex.code, code)
                if not draws:
                    continue
                self.families[game.family(pixel.name)].append(Known(vertex, pixel, draws))
                if i:
                    continue
                for slot, name in pixel.samplers.items():
                    name = sampler_name(name)
                    for draw in draws:
                        texture = draw[FETCH + 6 * slot:FETCH + 6 * slot + 6]
                        for key in ((game.family(pixel.name), name), name, slot):
                            self.textures[key][texture] += 1

    def texture(self, pixel, slot):
        name = sampler_name(pixel.samplers[slot])
        for key in ((game.family(pixel.name), name), name, slot):
            if self.textures.get(key):
                return self.textures[key].most_common(1)[0][0]
        return PLAIN_TEXTURE

    def draw(self, pixel, vertex, vertex_hash, pattern, pattern_pixel):
        """`pattern`, a draw with another variant of the material, turned into one with this pair."""
        draw = list(pattern)
        draw[2:6] = *split(vertex_hash), *split(game.digest(pixel.code))
        draw[PROGRAM] = vertex.program | pixel.program
        draw[CONTEXT] = pixel.context
        for slot, name in pixel.samplers.items():
            same = [s for s, other in pattern_pixel.samplers.items()
                    if sampler_name(other) == sampler_name(name)]
            at = FETCH + 6 * slot
            if same:
                draw[at:at + 6] = pattern[FETCH + 6 * same[0]:FETCH + 6 * same[0] + 6]
            else:
                draw[at:at + 6] = self.texture(pixel, slot)
        if draw[BLEND] & 0x1FFF1FFF != NO_BLENDING:
            # Mostly things that fade in or out for a moment: only the variant for every draw.
            draw[TYPE_AND_MASK] |= GENERAL_ONLY
        return tuple(draw)

    def vertex_names(self, pixel, relatives):
        """The vertex shaders the game uses with a pixel shader, going by their names."""
        shadow = re.search(r"sh0?[0-3]", pixel.name)
        shadow = shadow[0] if shadow else ""
        if is_car_paint(pixel):
            # One mesh that can be dented, for three distances, and one that cannot.
            distance = re.search(r"lod[12]", pixel.name)
            distance = distance[0] if distance else ""
            names = [f"carpaint{distance}{shadow}", f"carpaintsimple{shadow}"]
            if distance == "lod1":
                names.append(f"carpaintlod1dirt{shadow}")
                if "dirt" in pixel.name:
                    del names[0]
            return [name for name in names if name in self.vertex]
        names = []
        for known in relatives:
            stem = re.sub(r"sh[0-3]$", "", known.vertex.name)
            name = next((n for n in (stem + shadow, stem) if n in self.vertex), known.vertex.name)
            if name not in names:
                names.append(name)
        return names

    def vertex_codes(self, pixel, relatives):
        """Codes of the vertex shaders that go with a pixel shader, linked to it."""
        for vertex, other in self.seen_pairs:
            if other == game.digest(pixel.code) and vertex in self.seen:
                for origin, _ in self.origin((vertex, other)):
                    yield origin, self.seen[vertex][1]
        for name in self.vertex_names(pixel, relatives):
            for vertex in self.vertex[name]:
                for layout in list(self.layouts_of(name, relatives).values())[:LAYOUTS]:
                    code = game.apply_layout(vertex, *layout)
                    if code:
                        yield vertex, game.link(code, vertex, pixel)

    def layouts_of(self, name, relatives):
        if self.layouts.get(name):
            return self.layouts[name]
        result = {}
        if name.startswith("carpaint"):
            for other in ("carpaintsh1", "carpaintlod1sh1"):  # all cars have one kind of mesh
                result.update(self.layouts.get(other, {}))
        return result or self.layouts.get(relatives[0].vertex.name, {})

    def make(self, pixel):
        """{vertex shader hash: (code, draws)} for a pixel shader; empty without relatives."""
        relatives = self.families.get(game.family(pixel.name), [])
        mine = game.variant(pixel.name)
        relatives.sort(
            key=lambda k: len(game.variant(k.pixel.name) ^ mine)
            - 0.1 * difflib.SequenceMatcher(None, k.pixel.name, pixel.name).ratio()
        )
        if not relatives:
            return {}
        patterns = {}
        for known in relatives[:RELATIVES]:
            for draw in known.draws:
                patterns.setdefault(shader_state(draw), (draw, known.pixel))
        result = {}
        for vertex, code in self.vertex_codes(pixel, relatives):
            value = game.digest(code)
            if value not in result:
                result[value] = code, [
                    self.draw(pixel, vertex, value, *pattern) for pattern in patterns.values()
                ]
        return result


def is_car_paint(pixel):
    return pixel.name.startswith("carpaintlod")


def depth_only(relatives, pairs):
    """Shadows and the depth pass have no pixel shader: every vertex shader for them that was seen
    anywhere, in every state of a recorded one."""
    passes = {"shadow": {}, "prez": {}}
    recorded = set()
    for (vertex, pixel), draws in pairs.items():
        if pixel or not draws:
            continue
        recorded.add(vertex)
        for draw in draws:
            # Only the shadow map's depth is fixed point.
            kind = "prez" if draw[PASS] & 0x80 else "shadow"
            passes[kind].setdefault(shader_state(draw)[:4], draw)
    result = []
    for value, (pixel, code) in relatives.seen.items():
        if pixel or value in recorded:
            continue
        alike = []
        for shaders in relatives.vertex.values():
            for shader in shaders:
                if len(shader.code) == len(code) and re.search("shadow|prez", shader.name):
                    differs = [at for at in range(0, len(code), game.INSTRUCTION)
                               if code[at:at + 12] != shader.code[at:at + 12]]
                    if set(differs) <= set(game.vertex_fetches(shader.code)):
                        alike.append(shader)
        for shader in alike[:1]:
            kind = "shadow" if "shadow" in shader.name else "prez"
            for draw in passes[kind].values():
                draw = list(draw)
                draw[2:4] = split(value)
                result.append(tuple(draw))
    return result


def read_draws(patterns):
    pairs = {}
    for pattern in patterns:
        for path in sorted(glob.glob(pattern, recursive=True)):
            data = Path(path).read_bytes()
            data = data[:len(data) // RECORD.size * RECORD.size]
            for draw in RECORD.iter_unpack(data):
                pair = draw[2] | draw[3] << 32, draw[4] | draw[5] << 32
                pairs.setdefault(pair, {})[draw] = None
    return {pair: list(draws) for pair, draws in pairs.items()}


def build(tool, folder, shaders, draws, *options):
    """Runs the driver's part of the work; returns the set as {pair: {description}} and its report."""
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        game.write_store(f"{work}/all.xsh", shaders)
        Path(work, "draws").write_bytes(b"".join(RECORD.pack(*draw) for draw in draws))
        report = subprocess.run(
            [tool, "-o", folder, "-s", f"{work}/all.xsh", "-d", f"{work}/draws", *options],
            check=True, capture_output=True, text=True,
        ).stdout
    data = (folder / "seed.xpso").read_bytes()
    result = collections.defaultdict(set)
    for at in range(12, len(data), ENTRY_SIZE):
        vertex, _, pixel, _ = ENTRY.unpack_from(data, at + 8)
        result[vertex, pixel].add(data[at + 8:at + ENTRY_SIZE])
    return result, report


def read_phone_logs(paths):
    shaders, pairs = {}, set()
    for path in paths:
        content = Path(path).read_text(errors="replace")
        for value, kind in re.findall(r"Shader ([0-9A-F]{16}) (\w+) translated succ", content):
            shaders[int(value, 16)] = kind
        for vertex, pixel in re.findall(r"VS ([0-9A-F]{16}), PS ([0-9A-F]{16})", content):
            pairs.add((int(vertex, 16), int(pixel, 16)))
    return shaders, pairs


def check(relatives, pairs, shaders, tool, folder):
    truth, _ = build(tool, folder, shaders, [d for draws in pairs.values() for d in draws])
    made, tried, reached = [], [], set()
    extra = dict(shaders)
    for pair in pairs:
        if pair not in truth or pair[1] not in relatives.pixel:
            continue
        relatives.learn({p: draws for p, draws in pairs.items() if p != pair})
        tried.append(pair)
        for pixel in relatives.pixel[pair[1]]:
            for value, (code, draws) in relatives.make(pixel).items():
                extra[value] = False, code
                # Both variants, whatever the state: this is about the descriptions.
                made += [d[:TYPE_AND_MASK] + (d[TYPE_AND_MASK] & ~GENERAL_ONLY,)
                         + d[TYPE_AND_MASK + 1:] for d in draws]
                if value == pair[0]:
                    reached.add(pair)
    guess, _ = build(tool, folder, extra, made)
    count = lambda some: (sum(len(truth[p]) for p in some), sum(len(truth[p] & guess[p]) for p in some))
    print("hidden pairs: %d with %d pipelines, %d of these made from relatives" % (len(tried), *count(tried)))
    print("  with a relative and the right vertex shader: %d pairs with %d pipelines, %d made"
          % (len(reached), *count(reached)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--bundle", required=True)
    parser.add_argument("--tool", required=True)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--stores", action="append", required=True)
    parser.add_argument("--draws", action="append", required=True)
    parser.add_argument("--phone-logs", nargs="*", default=[])
    parser.add_argument("--sizes", help="'hash size' lines of a phone log, for pipeline_seed -c")
    parser.add_argument("--check", action="store_true")
    options = parser.parse_args()

    shaders = {}
    for pattern in options.stores:
        for path in glob.glob(pattern, recursive=True):
            shaders.update(game.read_store(path))
    pairs = read_draws(options.draws)
    relatives = Relatives(game.read_bundle(options.bundle), dict(shaders))
    phone_shaders, phone_pairs = read_phone_logs(options.phone_logs)

    if options.check:
        with tempfile.TemporaryDirectory() as work:
            check(relatives, pairs, shaders, options.tool, Path(work))

    # Pairs that only a phone log names help with their vertex layout.
    relatives.learn({**{pair: [] for pair in phone_pairs}, **pairs})
    draws = [draw for some in pairs.values() for draw in some]
    draws += depth_only(relatives, pairs)
    for value, variants in relatives.pixel.items():
        shaders.setdefault(value, (True, variants[0].code))
        for pixel in variants:
            for vertex, (code, made) in relatives.make(pixel).items():
                shaders.setdefault(vertex, (False, code))
                draws += made
    result, report = build(options.tool, options.out, shaders, draws,
                           *(["-c", options.sizes] if options.sizes else []))
    print(report.strip())
    for name in ("seed.xsh", "seed.xpso"):
        print(f"{name}: {(options.out / name).stat().st_size} bytes")

    if phone_shaders:
        have = {value for pair in result for value in pair}
        for kind in ("vertex", "pixel"):
            some = [value for value, k in phone_shaders.items() if k == kind]
            missing = [value for value in some if value not in have]
            names = [relatives.pixel[v][0].name if v in relatives.pixel else f"{v:016X}" for v in missing]
            print(f"phone {kind} shaders: {len(some)}, in the set {len(some) - len(missing)}; missing:", *names)
        missing = [pair for pair in phone_pairs if pair not in result]
        print(f"phone pairs named in the logs: {len(phone_pairs)}, in the set {len(phone_pairs) - len(missing)}")


if __name__ == "__main__":
    main()
