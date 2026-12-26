#!/usr/bin/env python3
"""
Enlarge and sharpen the loading screens of Arx Fatalis, which are only 320x390 pixels large and look blurry in VR.

The inputs are directories or .zip archives with graph/levels/, for example the unpacked .pak files of the game, later
ones override earlier ones. The results are written to <output>/graph/ with the names of the originals. Copy that
directory into the data directory of the game: it prefers them to the images in the .pak files, and shows them in the
same size as the originals.

The missing details are taken from the image itself: small patches of stone, wood or an edge look much the same at
slightly different sizes. The image is enlarged in small steps, and each patch gets the fine details of the most similar
one nearby in the image before the step, like in "Image and Video Upscaling from Local Self-Examples" by Freedman and
Fattal.

The results are made from the artwork of the game: they are for your own use, don't share them.

Requires Python 3.10+, Pillow, numpy, opencv-python(-headless), and astcenc for the .ktx files used on Quest.

Usage:
  python3 scripts/sharpen-loading-screens.py --format ktx -o out/quest unpacked     # Quest
  python3 scripts/sharpen-loading-screens.py --format png -o out/desktop unpacked   # Desktop
"""

from __future__ import annotations

import argparse
import concurrent.futures
import importlib.util
import io
import math
import os
import re
import sys
import tempfile
import time
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

# The images drawn by LoadLevelScreen(): the pictures and the progress bars
LOADING_SCREEN = re.compile(r"graph/(levels/level\d+/loading|interface/menus/load_full(_level)?)")
# Larger images (from a texture pack) are already sharp, the originals have at most 640x480 pixels
MAX_ORIGINAL_SIZE = 640

MAX_STEP = 1.8  # Images are only similar to themselves at similar sizes: enlarge at most this much at once
PATCH_RADIUS = 2  # Patches of 5x5 pixels
SEARCH_RADIUS = 5  # How far away similar patches are searched
DETAIL_AMOUNT = 0.8  # Weaker details than in the similar patches, or rough stone gets cracks
NOISE_LEVEL = 1.5  # Details weaker than this (of 255) are seen as noise and not sharpened
STRIP_HEIGHT = 16  # Rows searched at once: with more the arrays don't fit into the CPU cache, which is much slower

LUMA = np.array([0.299, 0.587, 0.114], np.float32)

# Importing the optimizer should not leave files in the source tree
sys.dont_write_bytecode = True

# Per process, see init_worker()
optimizer = None
reader = None


def load_optimizer():
    """Import optimize-quest3-textures.py, its name is not a valid module name."""
    path = Path(__file__).resolve().with_name("optimize-quest3-textures.py")
    spec = importlib.util.spec_from_file_location("optimize_quest3_textures", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def resize(image: np.ndarray, width: int, height: int) -> np.ndarray:
    smaller = width < image.shape[1]
    return cv2.resize(image, (width, height), interpolation=cv2.INTER_AREA if smaller else cv2.INTER_CUBIC)


def nearest_pixels(size: int, new_size: int) -> np.ndarray:
    """The pixel of a line of the given size at the position of each pixel of the enlarged line."""
    centers = (np.arange(new_size) + 0.5) * size / new_size - 0.5
    return np.clip(np.round(centers), 0, size - 1).astype(np.intp)


def enlarge_step(image: np.ndarray, new_width: int, new_height: int) -> np.ndarray:
    """Enlarge an image a little, with the fine details of similar patches of the image."""
    height, width = image.shape[:2]
    enlarged = resize(image, new_width, new_height)

    # As blurry as the enlarged image, but with known details: what is missing in it
    small_width = max(round(width * width / new_width), 1)
    small_height = max(round(height * height / new_height), 1)
    blurry = resize(resize(image, small_width, small_height), width, height)
    details = image - blurry
    strength = cv2.GaussianBlur((details @ LUMA) ** 2, (0, 0), 2.0)
    details *= (DETAIL_AMOUNT * strength / (strength + NOISE_LEVEL ** 2))[..., None]

    border = SEARCH_RADIUS + PATCH_RADIUS
    stride = width + 2 * border
    known = cv2.copyMakeBorder(blurry @ LUMA, border, border, border, border, cv2.BORDER_REPLICATE).ravel()
    details = cv2.copyMakeBorder(details, border, border, border, border, cv2.BORDER_REPLICATE).reshape(-1, 3)
    wanted = cv2.copyMakeBorder(enlarged @ LUMA, *[PATCH_RADIUS] * 4, cv2.BORDER_REPLICATE)

    # The pixels of a patch: where they are around its center in both images, and their weight
    patch = []
    for y in range(-PATCH_RADIUS, PATCH_RADIUS + 1):
        for x in range(-PATCH_RADIUS, PATCH_RADIUS + 1):
            area = (slice(PATCH_RADIUS + y, PATCH_RADIUS + y + new_height),
                    slice(PATCH_RADIUS + x, PATCH_RADIUS + x + new_width))
            weight = np.float32(math.exp(-(x * x + y * y) / (2 * (0.75 * PATCH_RADIUS) ** 2)))
            patch.append((y * stride + x, area, weight))

    # Find the most similar patch for each pixel of the enlarged image, the closest one if several are
    rows = nearest_pixels(height, new_height) + border
    columns = nearest_pixels(width, new_width) + border
    best = rows[:, None] * stride + columns[None, :]
    search = range(-SEARCH_RADIUS, SEARCH_RADIUS + 1)
    search_offsets = sorted(((y, x) for y in search for x in search), key=lambda offset: math.hypot(*offset))
    for top in range(0, new_height, STRIP_HEIGHT):
        strip = slice(top, top + STRIP_HEIGHT)
        center = best[strip].copy()
        targets = [(offset, wanted[area][strip], weight) for offset, area, weight in patch]
        best_difference = np.full(center.shape, np.inf, np.float32)
        for y, x in search_offsets:
            candidate = center + (y * stride + x)
            difference = np.zeros(center.shape, np.float32)
            for offset, target, weight in targets:
                delta = known.take(candidate + offset)
                delta -= target
                delta *= delta
                delta *= weight
                difference += delta
            better = difference < best_difference
            np.copyto(best[strip], candidate, where=better)
            np.copyto(best_difference, difference, where=better)

    # Each pixel is part of several patches: add the average of their details
    total = np.zeros((*wanted.shape, 3), np.float32)
    weights = np.zeros((*wanted.shape, 1), np.float32)
    for offset, area, weight in patch:
        total[area] += weight * details[best + offset]
        weights[area] += weight
    inside = (slice(PATCH_RADIUS, -PATCH_RADIUS), slice(PATCH_RADIUS, -PATCH_RADIUS))
    return enlarged + total[inside] / weights[inside]


def enlarge(rgb: np.ndarray, scale: float) -> np.ndarray:
    original = rgb.astype(np.float32)
    height, width = original.shape[:2]
    image = original
    steps = math.ceil(math.log(scale) / math.log(MAX_STEP))
    for step in range(1, steps + 1):
        step_scale = scale ** (step / steps)
        new_width, new_height = round(width * step_scale), round(height * step_scale)
        image = enlarge_step(image, new_width, new_height)
        for _ in range(3):
            # Made smaller again, it should be the same as the original
            image += resize(original - resize(image, width, height), new_width, new_height)
    return np.clip(np.round(image), 0, 255).astype(np.uint8)


class SharpImage:
    """Hands an image to convert_one() of the optimizer."""

    def __init__(self, data: bytes) -> None:
        self.data = data

    def read_bytes(self, src: str, inner: str) -> bytes:
        return self.data


def init_worker() -> None:
    global optimizer, reader
    cv2.setNumThreads(1)
    optimizer = load_optimizer()
    reader = optimizer.SourceReader()


def convert(rel_stem: str, src: str, inner: str, args: argparse.Namespace, astcenc: str, tmp_root: str) -> int:
    """Convert one image, returns the size of the new file, or 0 if it is already large enough."""
    image = Image.open(io.BytesIO(reader.read_bytes(src, inner))).convert("RGB")
    if max(image.size) > MAX_ORIGINAL_SIZE:
        return 0
    if rel_stem.startswith("graph/interface/"):
        # Black is transparent in the progress bars: the game gives their corners the colors next to them
        visible = Image.fromarray(np.asarray(image).any(axis=2).astype(np.uint8) * 255)
        image = optimizer.bleed_rgb_into_transparent(image, visible)

    out_dir = Path(args.output)
    out_path = out_dir / f"{rel_stem}.{args.format}"
    out_path.parent.mkdir(parents=True, exist_ok=True)

    result = Image.fromarray(enlarge(np.asarray(image), args.scale))
    if args.format == "png":
        result.save(out_path, optimize=True)
    else:
        png = io.BytesIO()
        result.save(png, format="PNG", compress_level=1)
        optimizer.convert_one(rel_stem, "", "", ".png", SharpImage(png.getvalue()), out_dir, astcenc,
                              args.block, args.block, args.quality, 0, 0.0, False, 0, args.block, tmp_root)
    return out_path.stat().st_size


def main() -> int:
    tool = load_optimizer()
    parser = argparse.ArgumentParser(description="Sharpen the loading screens of Arx Libertatis VR")
    parser.add_argument("inputs", nargs="+", help="Input directories or .zip archives (later overrides earlier)")
    parser.add_argument("-o", "--output", required=True, help="Output directory (will contain graph/)")
    parser.add_argument("--format", required=True, choices=("ktx", "png"),
                        help="ktx (ASTC) for Quest, png for the desktop")
    parser.add_argument("--scale", type=float, default=3.0,
                        help="How much larger the images get, more than 1 and up to 6 (default: 3)")
    parser.add_argument("--astcenc", default=None, help="Path to astcenc binary")
    parser.add_argument("--block", default="4x4", choices=sorted(tool.ASTC_GL_FORMATS.keys()),
                        help="ASTC block size (default: 4x4)")
    parser.add_argument("--quality", default="medium", choices=("fastest", "fast", "medium", "thorough"),
                        help="astcenc quality preset (default: medium)")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="Parallel worker processes")
    args = parser.parse_args()
    if not 1.0 < args.scale <= 6.0:
        parser.error("--scale must be more than 1 and at most 6")

    astcenc = tool.find_astcenc(args.astcenc) if args.format == "ktx" else ""

    start = time.monotonic()
    textures, _ = tool.collect_inputs(args.inputs)
    jobs = []
    for rel_stem, (src, inner, ext) in sorted(textures.items()):
        if not LOADING_SCREEN.fullmatch(rel_stem):
            continue
        if ext == ".ktx":
            print(f"  Warning: ignored {rel_stem}.ktx, use the image it was made from")
            continue
        jobs.append((rel_stem, src, inner))
    if not jobs:
        print("No graph/levels/level*/loading images found in the inputs", file=sys.stderr)
        return 1
    print(f"Sharpening {len(jobs)} images as {args.format}, {args.jobs} jobs")

    failed = 0
    converted = 0
    size = 0
    with tempfile.TemporaryDirectory(prefix="arx-loading-") as tmp_root:
        with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs, initializer=init_worker) as pool:
            futures = {pool.submit(convert, *job, args, astcenc, tmp_root): job[0] for job in jobs}
            for future in concurrent.futures.as_completed(futures):
                try:
                    bytes_written = future.result()
                except Exception as e:  # Go on with the others, the game uses the original for this one
                    failed += 1
                    print(f"  Warning: could not convert {futures[future]}: {e!r}")
                    continue
                if bytes_written:
                    converted += 1
                    size += bytes_written
                else:
                    print(f"  Skipped {futures[future]}, it is already large")

    print(f"Done in {time.monotonic() - start:.1f}s: {converted} images, {size / 1e6:.1f} MB"
          f" in {Path(args.output) / 'graph'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
