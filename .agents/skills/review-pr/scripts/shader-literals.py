#!/usr/bin/env python3
"""Check the HLSL string literals in D3D11Shaders.h against the limits of MSVC.

Usage: shader-literals.py [path to D3D11Shaders.h]

MSVC accepts at most 16380 bytes in one string literal and 65535 bytes in adjacent ones joined together.
Exits with 1 if a limit is exceeded, or if there is a raw string literal that it cannot assign to a declaration.
"""

import re
import sys
from pathlib import Path

MAX_LITERAL = 16380
MAX_JOINED = 65535

DECL = re.compile(rb"\bchar(?:\s*\*\s*(\w+)|\s+(\w+)\s*\[\])\s*=\s*")
RAW_LITERAL = re.compile(rb'R"([^(\s\\]{0,16})\((.*?)\)\1"', re.DOTALL)
SKIP = re.compile(rb"(?:\s|//[^\n]*|/\*.*?\*/)+", re.DOTALL)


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
            raw = RAW_LITERAL.match(source, pos)
            if raw:
                sizes.append(len(raw.group(2)))
                counted.add(raw.start())
                pos = raw.end()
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

    # Do not pass what was not measured, such as a literal after an #if or in another kind of declaration
    for raw in RAW_LITERAL.finditer(source):
        if raw.start() not in counted:
            line = source.count(b"\n", 0, raw.start()) + 1
            print(f"{path}:{line}: literal of {len(raw.group(2))} bytes was not counted, extend this script",
                  file=sys.stderr)
            failed = True

    if not checked:
        print(f"No shader sources found in {path}", file=sys.stderr)
        return 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
