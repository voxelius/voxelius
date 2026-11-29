#!/usr/bin/env python3
"""Reports spellings that differ from the forms already used by the project.

    python scripts/check-spelling.py
    python scripts/check-spelling.py server shared
    python scripts/check-spelling.py --no-fail client

The project is intentionally mixed: it writes neighbour/behaviour/cancelled and
color/center/initialize. The rules below encode that existing usage, not one national standard.
The checker walks the source directories, skips deps/, build/ and generated binaries, and returns
a non-zero status when it finds a deviation. The script that defines the rules is skipped.
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHECKER = Path(__file__).resolve()

SOURCE_DIRS = ("core", "shared", "client", "server", "data", "defaults", "misc", "scripts")
SKIP_DIRS = {"deps", "build", ".git", "__pycache__", ".dsh-vox2", "save"}
SOURCE_SUFFIXES = {
    ".c",
    ".cc",
    ".cpp",
    ".h",
    ".hh",
    ".hpp",
    ".json",
    ".lua",
    ".md",
    ".py",
    ".sh",
    ".bat",
    ".glsl",
    ".vert",
    ".frag",
    ".comp",
    ".yml",
    ".yaml",
}

# (rejected stem, preferred stem). Longest first so a suffix stays attached.
RULES = (
    ("initialis", "initializ"),
    ("serialis", "serializ"),
    ("normalis", "normaliz"),
    ("neighbor", "neighbour"),
    ("behavior", "behaviour"),
    ("canceled", "cancelled"),
    ("canceling", "cancelling"),
    ("centered", "centred"),
    ("centering", "centring"),
    ("modelling", "modeling"),
    ("modelled", "modeled"),
    ("artefact", "artifact"),
    ("licence", "license"),
    ("defence", "defense"),
    ("colour", "color"),
    ("grey", "gray"),
)

PATTERN = re.compile(r"\b(" + "|".join(re.escape(stem) for stem, _ in RULES) + r")([a-z]*)", re.IGNORECASE)


def match_case(source: str, replacement: str) -> str:
    if source.isupper():
        return replacement.upper()

    if source[0].isupper():
        return replacement[0].upper() + replacement[1:]

    return replacement.lower()


def suggestion(word: str) -> str | None:
    lower = word.lower()

    for rejected, preferred in RULES:
        if lower.startswith(rejected):
            suffix = lower[len(rejected) :]
            return match_case(word, preferred + suffix)

    return None


def is_source(path: Path) -> bool:
    if path.name == "CMakeLists.txt":
        return True

    return path.suffix.lower() in SOURCE_SUFFIXES


def iter_files(paths: list[Path]):
    for start in paths:
        if start.is_file():
            if start.resolve() != CHECKER:
                yield start
            continue

        for path in start.rglob("*"):
            if not path.is_file() or path.resolve() == CHECKER:
                continue

            if any(part in SKIP_DIRS for part in path.parts):
                continue

            if is_source(path):
                yield path


def check_file(path: Path) -> list[tuple[int, int, str, str]]:
    warnings = []

    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError as error:
        print(f"{path}: warning: unable to read: {error}", file=sys.stderr)
        return warnings

    for line_number, line in enumerate(text.splitlines(), start=1):
        for match in PATTERN.finditer(line):
            word = match.group(0)
            replacement = suggestion(word)

            if replacement is None or replacement == word:
                continue

            warnings.append((line_number, match.start() + 1, word, replacement))

    return warnings


def main() -> int:
    parser = argparse.ArgumentParser(description="Check source spelling against the project's existing usage")
    parser.add_argument("paths", nargs="*", help="files or directories; defaults to the source directories")
    parser.add_argument("--no-fail", action="store_true", help="return success even when warnings are found")
    args = parser.parse_args()

    if args.paths:
        paths = [Path(path) for path in args.paths]
    else:
        paths = [ROOT / path for path in SOURCE_DIRS]

    total = 0

    for path in sorted(iter_files(paths), key=lambda item: item.as_posix()):
        warnings = check_file(path)

        for line, column, word, replacement in warnings:
            resolved = path.resolve()

            try:
                relative = resolved.relative_to(ROOT)
            except ValueError:
                relative = resolved

            print(f"{relative.as_posix()}:{line}:{column}: warning: '{word}' -> '{replacement}'")
            total += 1

    if total:
        print(f"{total} spelling warning(s)")

    if total and not args.no_fail:
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
