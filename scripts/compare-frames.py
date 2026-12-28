#!/usr/bin/env python3
# Copyright (c) 2026 The reone project contributors
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

"""Compares the frames two engine builds draw, and where objects stand in them. See doc/frame-comparison.md."""

import argparse
import itertools
import math
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

# Arbitrary. Long enough for the main menu to be up before the first command.
MENU_FRAMES = 30
# TGA header: the image type is at byte 2, width and height at 12 and 14, bits per pixel at 16.
TGA_HEADER = struct.Struct("<2xB9xHHBx")
TGA_UNCOMPRESSED_TRUE_COLOUR = 2
SHADER_PACK = "shaderpack.erf"
CONFIG = "reone.cfg"
LOG = "engine.log"
# The console splits a command on spaces, so the capture gets a name without any and is moved afterwards.
CAPTURE = "capture.tga"
POSITIONS = "positions.txt"
# What a line of the positions holds before the name: the frame, an id, whether it is shown, four columns of three values
# and a checksum.
POSITION_FIELDS = 16
DEFAULT_SIZE = "800x600"
EXIT_DIFFERENT = 1
EXIT_ERROR = 2


class SceneError(Exception):
    """A scene that could not be captured or compared."""


def read_tga(path):
    data = path.read_bytes()
    if len(data) < TGA_HEADER.size:
        raise SceneError(f"{path} is not a TGA")
    kind, width, height, bits = TGA_HEADER.unpack_from(data)
    size = bits // 8
    pixels = data[TGA_HEADER.size:]
    if kind != TGA_UNCOMPRESSED_TRUE_COLOUR or size == 0 or len(pixels) != width * height * size:
        raise SceneError(f"{path} is not an uncompressed true-colour TGA of the size its header gives")
    return width, height, size, pixels


def count_differences(first, second):
    """Returns the number of differing pixels and the largest channel difference."""
    a_width, a_height, size, a = read_tga(first)
    b_width, b_height, b_size, b = read_tga(second)
    if (a_width, a_height, size) != (b_width, b_height, b_size):
        raise SceneError(f"{first.name} and {second.name} differ in size or depth")
    if a == b:
        return 0, 0
    pixels = 0
    largest = 0
    for offset in range(0, len(a), size):
        ours = a[offset:offset + size]
        theirs = b[offset:offset + size]
        if ours != theirs:
            pixels += 1
            largest = max(largest, max(abs(x - y) for x, y in zip(ours, theirs)))
    return pixels, largest


def describe_position(ours, theirs):
    """Says what two unlike lines of positions are about, one of them None if its build has no such line, and how they differ."""
    a, b = (line.decode(errors="replace").split(maxsplit=POSITION_FIELDS) if line else None for line in (ours, theirs))
    known = a or b
    name = known[POSITION_FIELDS].strip() if len(known) > POSITION_FIELDS else f"object {known[1]}"
    if not (a and b):
        what = "in one build only"
    elif a[2] != b[2]:
        what = "shown in one build only"
    elif a[12:15] != b[12:15]:
        try:
            distance = math.dist(*([float.fromhex(value) for value in fields[12:15]] for fields in (a, b)))
        except ValueError:
            distance = math.nan
        what = f"{distance:.3g} m away"
    elif a[3:12] != b[3:12]:
        what = "turned"
    else:
        what = "with a part moved or hidden"
    return f"{name} at frame {known[0]}, {what}"


def format_of(positions):
    """Returns the number of the format that a file of positions gives in its first line. The first format gave none."""
    with positions.open("rb") as file:
        word, _, number = file.readline().partition(b" ")
    return int(number) if word == b"format" else 1


def read_frames(positions):
    """Yields each frame's number and its lines, by what they are about: its id and name, and which of several alike it is."""
    objects = (line for line in positions if not line.startswith(b"format "))
    for number, lines in itertools.groupby(objects, key=lambda line: int(line.split(maxsplit=1)[0])):
        frame = {}
        for line in lines:
            fields = line.split(maxsplit=POSITION_FIELDS)
            subject = (fields[1], *fields[POSITION_FIELDS:])
            alike = 0
            while (subject, alike) in frame:
                alike += 1
            frame[subject, alike] = line
        yield number, frame


def pair_frames(first, second):
    """Yields the frames of both by number, an empty one where either has none of that number."""
    ours, theirs = next(first, None), next(second, None)
    while ours or theirs:
        number = min(frame[0] for frame in (ours, theirs) if frame)
        yield tuple(frame[1] if frame and frame[0] == number else {} for frame in (ours, theirs))
        if ours and ours[0] == number:
            ours = next(first, None)
        if theirs and theirs[0] == number:
            theirs = next(second, None)


def count_moved(first, second):
    """Returns how many positions there are in either file, how many differ, and what the first of those shows."""
    total = moved = 0
    example = None
    with first.open("rb") as a, second.open("rb") as b:
        for ours, theirs in pair_frames(read_frames(a), read_frames(b)):
            subjects = [*ours, *(subject for subject in theirs if subject not in ours)]
            total += len(subjects)
            for subject in subjects:
                lines = ours.get(subject), theirs.get(subject)
                if lines[0] != lines[1]:
                    moved += 1
                    example = example or describe_position(*lines)
    return total, moved, example


def capture(engine, run_dir, config, game, scene, frames, commands, engine_args, out, timeout):
    """
    Runs the engine in a fresh folder holding its own shader pack, and moves the frame it captures to out and the
    positions it writes beside it. An engine without the capturepositions command writes none.
    """
    shutil.rmtree(run_dir, ignore_errors=True)
    run_dir.mkdir(parents=True)
    pack = engine.parent / SHADER_PACK
    if not pack.exists():
        raise SceneError(f"no {SHADER_PACK} beside {engine}")
    shutil.copyfile(pack, run_dir / SHADER_PACK)
    if config:
        shutil.copyfile(config, run_dir / CONFIG)
    else:
        # Keep logs local and don't inherit the user's XDG configuration.
        (run_dir / CONFIG).touch()

    lines = ["seed 1", f"pause {MENU_FRAMES}"]
    if scene != "menu":
        lines.append(f"warp {scene}")
    lines.append(f"capturepositions {POSITIONS}")
    lines += commands
    lines += [f"pause {frames}", f"capture {CAPTURE}", "quit"]
    script = run_dir / "commands.txt"
    script.write_text("\n".join(lines) + "\n")

    positions = out.with_suffix(".txt")
    out.unlink(missing_ok=True)
    positions.unlink(missing_ok=True)
    try:
        result = subprocess.run(
            [str(engine), "--headless", "1", "--game", str(game), "--commands-file", str(script), *engine_args],
            cwd=run_dir, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout, check=False)
    except subprocess.TimeoutExpired:
        raise SceneError(f"{engine.name} did not finish in {timeout} seconds") from None
    except OSError as error:
        raise SceneError(f"{engine} could not be run: {error}") from None

    log = run_dir / LOG
    errors = [line for line in log.read_text(errors="replace").splitlines() if " ERROR " in line] if log.exists() else []
    if errors:
        raise SceneError(f"{engine.name} logged an error: {errors[0]}")
    if result.returncode != 0:
        raise SceneError(f"{engine.name} exited with {result.returncode}; see {log}")
    if not (run_dir / CAPTURE).exists():
        raise SceneError(f"{engine.name} captured no frame; see {log}")
    shutil.move(run_dir / CAPTURE, out)
    if (run_dir / POSITIONS).exists():
        shutil.move(run_dir / POSITIONS, positions)


def compare_positions(baseline, repeat, changed):
    """Returns what was compared and, unless it is the same in all three, how it differs."""
    if not baseline.exists():
        changed.unlink(missing_ok=True)
        return "frame only, the baseline writes no positions", None
    if not changed.exists():
        raise SceneError("the changed build wrote no positions, though the baseline did")
    formats = [format_of(path) for path in (baseline, changed)]
    if formats[0] != formats[1]:
        for path in (baseline, repeat, changed):
            path.unlink()
        return f"frame only, the builds write positions of formats {formats[0]} and {formats[1]}", None
    total, moved, example = count_moved(baseline, changed)
    _, noise, _ = count_moved(baseline, repeat)
    if noise:
        return None, (f"positions not reproducible, the baseline differs from itself in {noise} of {total}; "
                      f"the changed build differs in {moved}")
    if moved:
        return None, f"{moved} of {total} positions differ, first {example}"
    for path in (baseline, repeat, changed):
        path.unlink()
    return f"frame and {total} positions" if total else "frame only, the scene has no area", None


def compare_scene(scene, runs, args, engine_args, out):
    """Captures the scene from each run and returns a line to print and whether the builds match."""
    shots = {}
    for label, engine in runs:
        shots[label] = out / f"{scene}-{label}.tga"
        capture(engine, out / f"run-{label}", args.config, args.game.resolve(), scene, args.frames,
                args.command, engine_args, shots[label], args.timeout)
    noise, _ = count_differences(shots["baseline"], shots["repeat"])
    pixels, largest = count_differences(shots["baseline"], shots["changed"])
    compared, moved = compare_positions(*(shots[label].with_suffix(".txt") for label in ("baseline", "repeat", "changed")))
    differences = []
    if noise:
        differences.append(f"not reproducible, the baseline differs from itself in {noise} pixels; "
                           f"the changed build differs in {pixels}")
    elif pixels:
        differences.append(f"{pixels} pixels differ, by up to {largest} of 255 in a channel")
    if moved:
        differences.append(moved)
    if differences:
        return f"{scene}: {'; '.join(differences)}", False
    return f"{scene}: identical ({compared})", True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path, help="the engine built before the change")
    parser.add_argument("changed", type=Path, help="the engine built with the change")
    parser.add_argument("--game", type=Path, required=True, help="the game's folder")
    parser.add_argument("--scene", action="append", default=[], metavar="MODULE",
                        help="a module to warp to, or 'menu'; may be repeated (default: menu)")
    parser.add_argument("--frames", type=int, default=600,
                        help="frames drawn before the capture (default: 600, by when the menu has settled)")
    parser.add_argument("--size", metavar="WIDTHxHEIGHT",
                        help=f"the frame's size (default: {DEFAULT_SIZE}, or the configuration's with --config)")
    parser.add_argument("--command", action="append", default=[], metavar="COMMAND",
                        help="a console command to run right after the warp; may be repeated")
    parser.add_argument("--engine-arg", action="append", default=[], metavar="ARG",
                        help="an extra engine argument, such as --pbr=1; may be repeated")
    parser.add_argument("--config", type=Path, help="a reone.cfg for both engines (default: none, so the engine's defaults)")
    parser.add_argument("--out", type=Path, default=Path("frame-comparison"), help="where the captures go")
    parser.add_argument("--timeout", type=int, default=300, help="seconds to allow each engine run (default: 300)")
    args = parser.parse_args()

    baseline = args.baseline.resolve()
    changed = args.changed.resolve()
    for path in (baseline, changed, args.game, *([args.config] if args.config else [])):
        if not path.exists():
            parser.error(f"{path} does not exist")
    scenes = args.scene or ["menu"]
    for scene in scenes:
        if not re.fullmatch(r"\w+", scene):
            parser.error(f"'{scene}' is not a module's name")
    size = args.size or (None if args.config else DEFAULT_SIZE)
    engine_args = list(args.engine_arg)
    if size:
        width, _, height = size.partition("x")
        if not (width.isdigit() and height.isdigit()):
            parser.error(f"'{size}' is not a size such as {DEFAULT_SIZE}")
        engine_args = ["--width", width, "--height", height, *engine_args]
    if baseline != changed and baseline.parent == changed.parent:
        print(f"warning: both engines are in {baseline.parent} and share its {SHADER_PACK}, "
              "so a change to the shaders will not show", file=sys.stderr)

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    runs = (("baseline", baseline), ("repeat", baseline), ("changed", changed))
    status = 0
    for scene in scenes:
        try:
            line, same = compare_scene(scene, runs, args, engine_args, out)
        except SceneError as error:
            print(f"{scene}: error, {error}")
            status = EXIT_ERROR
            continue
        print(line)
        if not same and status == 0:
            status = EXIT_DIFFERENT
    return status


if __name__ == "__main__":
    sys.exit(main())
