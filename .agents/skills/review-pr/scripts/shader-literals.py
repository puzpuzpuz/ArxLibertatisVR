#!/usr/bin/env python3
"""Check the HLSL string literals in D3D11Shaders.h against the limits of MSVC.

Usage: shader-literals.py [path to D3D11Shaders.h]

MSVC accepts at most 16380 bytes in one string literal and 65535 bytes in adjacent ones joined together.
Exits with 1 if a limit is exceeded.
"""

import re
import sys
from pathlib import Path

MAX_LITERAL = 16380
MAX_JOINED = 65535


def main() -> int:
    path = Path(sys.argv[1] if len(sys.argv) > 1 else "src/graphics/d3d11/D3D11Shaders.h")
    source = path.read_bytes()
    arrays = list(re.finditer(rb"char\s+(\w+)\[\]\s*=\s*", source))
    if not arrays:
        print(f"No shader sources found in {path}", file=sys.stderr)
        return 1

    failed = False
    for index, array in enumerate(arrays):
        end = arrays[index + 1].start() if index + 1 < len(arrays) else len(source)
        sizes = [len(m.group(1)) for m in re.finditer(rb'R"HLSL\((.*?)\)HLSL"', source[array.end():end], re.DOTALL)]
        if not sizes:
            continue
        exceeded = max(sizes) > MAX_LITERAL or sum(sizes) > MAX_JOINED
        failed = failed or exceeded
        print(f"{array.group(1).decode()}: joined {sum(sizes)} of {MAX_JOINED}, "
              f"largest literal {max(sizes)} of {MAX_LITERAL}{'  TOO LONG' if exceeded else ''}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
