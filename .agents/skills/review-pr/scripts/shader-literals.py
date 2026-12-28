#!/usr/bin/env python3
"""Check the HLSL string literals in D3D11Shaders.h against the limits of MSVC.

Usage: shader-literals.py [path to D3D11Shaders.h]

MSVC accepts at most 16380 bytes in one string literal and 65535 bytes in adjacent ones joined together.
Exits with 1 if a limit is exceeded, or if there is a literal that it cannot measure. Escape sequences in ordinary
literals are counted as written, which is never too small.
"""

import re
import sys
from pathlib import Path

MAX_LITERAL = 16380
MAX_JOINED = 65535

DECL = re.compile(rb"\bchar(?:\s*\*\s*(\w+)|\s+(\w+)\s*\[\])\s*=\s*")
COMMENT = rb"//[^\n]*|/\*.*?\*/"
RAW = rb'R"(?P<delimiter>[^(\s\\]{0,16})\((?P<raw>.*?)\)(?P=delimiter)"'
ORDINARY = rb'"(?P<ordinary>(?:[^"\\\n]|\\.)*)"'
LITERAL = re.compile(RAW + rb"|" + ORDINARY, re.DOTALL)
SKIP = re.compile(rb"(?:\s|" + COMMENT + rb")+", re.DOTALL)
TOKEN = re.compile(COMMENT + rb"|" + RAW + rb"|" + ORDINARY, re.DOTALL)


def size_of(literal: re.Match) -> int:
    raw = literal.group("raw")
    return len(literal.group("ordinary") if raw is None else raw)


def main() -> int:
    path = Path(sys.argv[1] if len(sys.argv) > 1 else "src/graphics/d3d11/D3D11Shaders.h")
    source = path.read_bytes().replace(b"\r\n", b"\n")

    checked = 0
    failed = False
    counted = set()
    last_end = 0
    for decl in DECL.finditer(source):
        if decl.start() < last_end:
            continue
        name = (decl.group(1) or decl.group(2)).decode()
        sizes = []
        pos = decl.end()
        while pos < len(source):
            skip = SKIP.match(source, pos)
            if skip:
                pos = skip.end()
            literal = LITERAL.match(source, pos)
            if literal:
                sizes.append(size_of(literal))
                counted.add(literal.start())
                pos = literal.end()
                continue
            break
        if not sizes:
            continue
        last_end = pos
        checked += 1
        exceeded = max(sizes) > MAX_LITERAL or sum(sizes) > MAX_JOINED
        failed = failed or exceeded
        print(f"{name}: joined {sum(sizes)} of {MAX_JOINED}, "
              f"largest literal {max(sizes)} of {MAX_LITERAL}{'  TOO LONG' if exceeded else ''}")

        if source[pos:pos + 1] != b";":
            line = source.count(b"\n", 0, pos) + 1
            print(f"{path}:{line}: {name} does not end after its literals, extend this script", file=sys.stderr)
            failed = True

    # Do not pass what was not measured, such as a literal after an #if or in another kind of declaration.
    # Short ordinary literals are everywhere, such as in #include, and only matter if they are too long.
    for token in TOKEN.finditer(source):
        if token.group("raw") is None and token.group("ordinary") is None:
            continue
        if token.start() in counted or (token.group("raw") is None and size_of(token) <= MAX_LITERAL):
            continue
        line = source.count(b"\n", 0, token.start()) + 1
        print(f"{path}:{line}: literal of {size_of(token)} bytes was not counted, extend this script", file=sys.stderr)
        failed = True

    if not checked:
        print(f"No shader sources found in {path}", file=sys.stderr)
        return 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
