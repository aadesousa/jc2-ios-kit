#!/usr/bin/env python3
"""Fills local/ with what the code generator and the Linux test build need.

    python3 stage.py IMAGE.iso

The image is checked first (tools/check_disc.py). local/ is ignored by git: default.xex and the
code generated from it must never be committed. A file that is already right is left alone, so a
second run changes nothing and the next build stays incremental.
"""
import os
import shutil
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "tools"))
import check_disc  # noqa: E402

GAME = "Just Cause 2"
LOCAL = HERE / "local"

# Where in local/ each repository file goes.
COPIES = {
    "jc2_manifest.toml": "jc2_manifest.toml",
    "CMakeLists.txt": "linux-app/CMakeLists.txt",
    "src/main.cpp": "linux-app/main.cpp",
    "src/input_script.cpp": "linux-app/input_script.cpp",
    "src/test_stats.cpp": "linux-app/test_stats.cpp",
    "src/latency_probe.cpp": "linux-app/latency_probe.cpp",
    "src/game_fixes.cpp": "game_fixes.cpp",
    "src/game_fixes.h": "game_fixes.h",
    "src/grapple_mod.cpp": "grapple_mod.cpp",
    "src/grapple_mod.h": "grapple_mod.h",
    "src/ammo_mod.cpp": "ammo_mod.cpp",
    "src/ammo_mod.h": "ammo_mod.h",
    "src/view_mod.cpp": "view_mod.cpp",
    "src/view_mod.h": "view_mod.h",
    "src/speed_mod.cpp": "speed_mod.cpp",
    "src/speed_mod.h": "speed_mod.h",
    "src/steer_mod.cpp": "steer_mod.cpp",
    "src/steer_mod.h": "steer_mod.h",
    "src/tether_mod.cpp": "tether_mod.cpp",
    "src/tether_mod.h": "tether_mod.h",
    "src/target_mod.cpp": "target_mod.cpp",
    "src/target_mod.h": "target_mod.h",
    "src/pickup_mod.cpp": "pickup_mod.cpp",
    "src/pickup_mod.h": "pickup_mod.h",
    "src/wide_mod.cpp": "wide_mod.cpp",
    "src/wide_mod.h": "wide_mod.h",
    "src/minimap_mod.cpp": "minimap_mod.cpp",
    "src/minimap_mod.h": "minimap_mod.h",
    "src/shader_guard.cpp": "shader_guard.cpp",
    "src/shader_guard.h": "shader_guard.h",
    "src/forest_draws.cpp": "forest_draws.cpp",
    "src/small_draws.cpp": "small_draws.cpp",
    "src/log_writer.h": "log_writer.h",
    "src/load_log.cpp": "load_log.cpp",
    "src/frame_pacing.cpp": "frame_pacing.cpp",
}
# What earlier versions of this script put there and this one does not.
RETIRED = ("src/renderer_options.h",)
TEMPLATES = "templates"


def wanted_files(code):
    """The whole plan as {path below local/: bytes}, read before anything is written."""
    plan = {f"input/{name}": content for name, content in code.items()}
    for target, source in COPIES.items():
        plan[target] = (HERE / source).read_bytes()
    templates = HERE / TEMPLATES
    if templates.is_dir():
        for path in sorted(templates.rglob("*")):
            if path.is_file():
                plan[f"{TEMPLATES}/{path.relative_to(templates).as_posix()}"] = path.read_bytes()
    return plan


def put(path, content):
    """Writes through a temporary file and a rename, so no half-written file can be seen."""
    if path.is_file() and path.read_bytes() == content:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    handle, temporary = tempfile.mkstemp(dir=path.parent, prefix=".stage-")
    try:
        with os.fdopen(handle, "wb") as file:
            file.write(content)
        os.replace(temporary, path)
    except BaseException:
        os.unlink(temporary)
        raise
    return True


def remove_leftovers(plan):
    removed = 0
    for name in RETIRED:
        if (LOCAL / name).is_file():
            (LOCAL / name).unlink()
            removed += 1
    staged_templates = LOCAL / TEMPLATES
    if staged_templates.is_dir():
        if not any(name.startswith(TEMPLATES + "/") for name in plan):
            shutil.rmtree(staged_templates)
            return removed + 1
        for path in sorted(staged_templates.rglob("*")):
            if path.is_file() and path.relative_to(LOCAL).as_posix() not in plan:
                path.unlink()
                removed += 1
    return removed


def main(arguments):
    if len(arguments) != 1:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        code = check_disc.expect_disc(arguments[0], check_disc.load_manifest())
        plan = wanted_files(code)
        LOCAL.mkdir(mode=0o700, exist_ok=True)
        written = sum(put(LOCAL / name, content) for name, content in plan.items())
        removed = remove_leftovers(plan)
    except (ValueError, OSError) as error:
        print(f"FAIL {GAME}: {error}")
        return 1
    print(f"Staged in {LOCAL}: {len(plan)} files ({written} written, {removed} old ones removed). "
          "Next: linux-app/codegen.sh, then linux-app/build.sh")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
