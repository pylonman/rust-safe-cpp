#!/usr/bin/env python3
"""Checks that the code in references/ is the code in example-project, which the gate compiles.

The Meson and clang-tidy templates must match its files. Every C++ block must appear in its
headers, apart from the block's own #include lines, unless it is listed as a sketch below.
"""

import pathlib
import re
import sys

TESTS = pathlib.Path(__file__).resolve().parent
REFERENCES = TESTS.parent / "references"
PROJECT = TESTS / "example-project"

# Blocks that use types or functions they don't define, by a piece of their text.
SKETCHES = [
    "auto parse_and_connect(",
    "struct Document {",
    "class FileDescriptor final",
    "const auto normalized = ",
    "concept ByteSink = ",
    "void log_endpoint(",
    "auto write_bytes(",
]


def blocks(name: str, language: str) -> list[str]:
    text = (REFERENCES / name).read_text()
    return re.findall(rf"^```{language}\n(.*?)^```$", text, re.S | re.M)


def code(text: str) -> str:
    lines = [line for line in text.splitlines() if not line.startswith(("#include", "#pragma"))]
    return re.sub(r"\n{2,}", "\n", "\n".join(lines)).strip()


errors = []
toolchain = "toolchain-meson.md"
meson = (PROJECT / "meson.build").read_text().replace(", 'src/patterns.cpp'", "")
if blocks(toolchain, "meson") != [meson]:
    errors.append(f"{toolchain}: the meson.build template differs from example-project/meson.build")
if blocks(toolchain, "yaml") != [(PROJECT / ".clang-tidy").read_text()]:
    errors.append(f"{toolchain}: the .clang-tidy template differs from example-project/.clang-tidy")

headers = [code(path.read_text()) for path in sorted(PROJECT.rglob("*.hpp"))]
compiled = 0
for name in ("patterns-cpp26.md", "ffi-interop.md"):
    for block in blocks(name, "cpp"):
        if any(sketch in block for sketch in SKETCHES):
            continue
        # A block may show definitions from separate places in a header, split at blank lines.
        pieces = [code(piece) for piece in re.split(r"\n\n(?=\S)", block)]
        missing = [p for p in pieces if p and not any(p in header for header in headers)]
        compiled += not missing
        errors += [f"{name}: not in example-project:\n{piece}\n" for piece in missing]

if errors:
    sys.exit("\n".join(errors))
print(f"docs match the example project ({compiled} C++ blocks)")
