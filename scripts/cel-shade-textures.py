#!/usr/bin/env python3
"""
Draw flat tones and ink lines into the 3D textures and icons of Arx Fatalis for the "Cel shading" video option.

The inputs are directories or .zip archives with graph/obj3d/ textures and graph/interface/ icons, for example the
unpacked .pak files of the game or HD texture packs, later ones override earlier ones. The results are written to
<output>/cel_shading/. Copy that directory into the data directory of the game, next to graph/. The game uses these
textures instead of the ones with the same names while cel shading is enabled, the originals are not changed.

Requires Python 3.9+, Pillow, numpy, opencv-python(-headless), and astcenc for the .ktx files used on Quest.

Usage:
  python3 scripts/cel-shade-textures.py --format ktx -o out/quest graph_dir pack1.zip   # Quest
  python3 scripts/cel-shade-textures.py --format png -o out/desktop graph_dir           # Desktop
"""

from __future__ import annotations

import argparse
import concurrent.futures
import importlib.util
import io
import os
import sys
import tempfile
import time
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

OUTPUT_DIR = "cel_shading"

# Smaller textures are enlarged, the lines need some room
MIN_SIZE = 512
MAX_SIZE = 1024

SMOOTHING = 11.0  # Color difference up to which details are smoothed away
TONE_STEP = 8.0  # Lightness between two tones
TONE_AMOUNT = 0.72  # 0 = smooth shades, 1 = only flat tones
DETAIL_AMOUNT = 0.2  # How much of the fine details stays
MODEL_INK = 0.8  # Lighter lines for models, they are seen up close

MODEL_PREFIXES = ("npc_", "item", "weap", "arm", "fix")

# Icons are enlarged, the game shows them in the size of the originals. The other images of the interface (gauges, bags,
# containers) come with the game, see draw-cel-shading-hud.py.
ICON_SCALE = 4
ICON_OVERSAMPLING = 2
ICON_TONES = 5  # Number of tones from black to white
ICON_LINE = 1.0  # Width of the outlines in pixels of the original
ICON_PREFIXES = ("graph/interface/icons/", "graph/interface/cursors/", "graph/interface/bars/aim_",
                 "graph/interface/bars/flash_")
ICON_INK = (0.055, 0.045, 0.06)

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


def blur(image: np.ndarray, sigma: float) -> np.ndarray:
    return cv2.GaussianBlur(image, (0, 0), sigma, borderType=cv2.BORDER_REFLECT)


def wrap_border(image: np.ndarray, size: int) -> np.ndarray:
    return cv2.copyMakeBorder(image, size, size, size, size, cv2.BORDER_WRAP)


def sample(image: np.ndarray, x: np.ndarray, y: np.ndarray, interpolation: int = cv2.INTER_LINEAR) -> np.ndarray:
    return cv2.remap(image, x, y, interpolation, borderMode=cv2.BORDER_REFLECT)


def draw_lines(lightness: np.ndarray, scale: float, length: int, threshold: float, softness: float) -> np.ndarray:
    """
    Find dark lines: a difference of Gaussians across the shapes, averaged along them so that lines go on and dots vanish
    (Kang et al., "Coherent Line Drawing"). Returns 0 (no line) to 1.
    """
    h, w = lightness.shape

    # Direction across the shapes (nx, ny) from the structure tensor
    base = blur(lightness, 0.6 * scale)
    gx = cv2.Sobel(base, cv2.CV_32F, 1, 0, ksize=3)
    gy = cv2.Sobel(base, cv2.CV_32F, 0, 1, ksize=3)
    xx, xy, yy = (blur(v, 2.6 * scale) for v in (gx * gx, gx * gy, gy * gy))
    angle = 0.5 * np.arctan2(2 * xy, xx - yy)
    coherence = np.sqrt((xx - yy) ** 2 + 4 * xy * xy) / (xx + yy + 1e-3)
    nx, ny = np.cos(angle), np.sin(angle)

    # Difference of Gaussians across the shapes
    x, y = np.meshgrid(np.arange(w, dtype=np.float32), np.arange(h, dtype=np.float32))
    sigma_center = 0.85 * scale
    sigma_around = 2.2 * sigma_center
    radius = int(np.ceil(2 * sigma_around))
    offsets = np.arange(-radius, radius + 1, dtype=np.float32)
    center = np.exp(-offsets * offsets / (2 * sigma_center ** 2))
    center /= center.sum()
    around = np.exp(-offsets * offsets / (2 * sigma_around ** 2))
    around /= around.sum()
    response = np.zeros_like(lightness)
    for offset, weight_center, weight_around in zip(offsets, center, around):
        response += sample(lightness, x + nx * offset, y + ny * offset) * (0.985 * weight_around - weight_center)

    # Average along the shapes, in both directions
    steps = int(length * scale)
    lines = response.copy()
    total = 1.0
    for direction in (-1, 1):
        px, py = x.copy(), y.copy()
        dx, dy = -ny * direction, nx * direction
        for i in range(1, steps + 1):
            px += dx
            py += dy
            weight = float(np.exp(-i * i / (2 * (steps / 2.0) ** 2)))
            lines += sample(response, px, py) * weight
            total += weight
            tx = -sample(ny, px, py, cv2.INTER_NEAREST)
            ty = sample(nx, px, py, cv2.INTER_NEAREST)
            sign = np.where(tx * dx + ty * dy < 0, -1, 1).astype(np.float32)
            dx, dy = tx * sign, ty * sign
    lines /= total

    # Relative to the contrast around, so that dull textures have lines too
    contrast = blur(np.abs(lightness - blur(lightness, 8 * scale)), 14 * scale)
    lines = lines / (0.35 * contrast + 1.1)
    return np.clip((lines - threshold) / softness, 0, 1) * np.clip(coherence * 1.8 + 0.25, 0, 1)


def flatten_tones(lightness: np.ndarray, smooth: np.ndarray, size: int) -> np.ndarray:
    """Reduce the lightness to a few tones, relative to the lightness around, with borders that are one texel wide."""
    around = blur(lightness, size * 0.045)
    level = (smooth - around) / TONE_STEP
    gx = cv2.Sobel(level, cv2.CV_32F, 1, 0, ksize=3) / 8
    gy = cv2.Sobel(level, cv2.CV_32F, 0, 1, ksize=3) / 8
    border = np.clip(np.sqrt(gx * gx + gy * gy) * 0.9, 0.06, 0.5)
    t = np.clip((level - np.floor(level) - 0.5) / (2 * border) + 0.5, 0, 1)
    tones = around + (np.floor(level) + t * t * (3 - 2 * t)) * TONE_STEP * 1.05
    return smooth * (1 - TONE_AMOUNT) + tones * TONE_AMOUNT + (lightness - smooth) * DETAIL_AMOUNT


def cel_shade(rgb: np.ndarray, line_width: float, ink_amount: float) -> np.ndarray:
    """Draw an RGB image in the ink & cel style. Small images are enlarged."""
    scale = 1
    while max(rgb.shape[:2]) * scale < MIN_SIZE:
        scale *= 2
    if scale > 1:
        border = 8
        rgb = cv2.resize(wrap_border(rgb, border), None, fx=scale, fy=scale, interpolation=cv2.INTER_CUBIC)
        border *= scale
        rgb = rgb[border:-border, border:-border]
    h, w = rgb.shape[:2]
    size = max(h, w)

    # Most of these textures are tiled
    border = min(64, h - 1, w - 1)
    lab = cv2.cvtColor(wrap_border(rgb, border).astype(np.float32) / 255, cv2.COLOR_RGB2LAB)
    lightness = lab[..., 0]
    smooth = lab
    for _ in range(2):
        smooth = cv2.bilateralFilter(smooth, 9, SMOOTHING, 3.0)

    line_scale = max(size / 1024.0, 0.6) * line_width
    fine = draw_lines(lightness, line_scale, 7, 0.55, 0.55)
    bold = draw_lines(lightness, line_scale * 2.1, 6, 0.62, 0.5)
    ink = np.maximum(fine * 0.8, bold) * ink_amount

    lightness = flatten_tones(lightness, smooth[..., 0], size) * (1 - 0.9 * ink)
    saturation = 1.08 * (1 - 0.6 * ink)
    lab = np.dstack([np.clip(lightness, 0, 100), smooth[..., 1] * saturation, smooth[..., 2] * saturation])
    result = np.clip(cv2.cvtColor(lab.astype(np.float32), cv2.COLOR_LAB2RGB), 0, 1)
    return (result[border:border + h, border:border + w] * 255 + 0.5).astype(np.uint8)


def smoothstep(low: float, high: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def fill_small_holes(rgb: np.ndarray, shape: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Black is transparent in the originals, but black dots inside an icon belong to it. Dithering becomes a shade."""
    h, w = shape.shape
    count, labels, stats, _ = cv2.connectedComponentsWithStats((shape == 0).astype(np.uint8), connectivity=4)
    dots = np.zeros_like(shape)
    shape = shape.copy()
    for i in range(1, count):
        x, y, width, height, area = stats[i]
        if area <= 6 and x > 0 and y > 0 and x + width < w and y + height < h:
            shape[labels == i] = 1
            if area == 1:
                dots[labels == i] = 1
    if dots.sum() > 20:
        dithered = cv2.dilate(dots, np.ones((3, 3), np.uint8)) * shape
        weight = cv2.blur(shape, (3, 3))
        average = cv2.blur(rgb * shape[..., None], (3, 3)) / np.maximum(weight, 1e-3)[..., None]
        rgb = np.where(dithered[..., None] > 0, average, rgb)
    return rgb, shape


def extend_colors(rgb: np.ndarray, known: np.ndarray, distance: int) -> np.ndarray:
    """Continue the colors at the edge into the transparent part."""
    rgb = rgb * known[..., None]
    known = known.copy()
    kernel = np.ones((3, 3), np.float32)
    for _ in range(distance):
        total = cv2.filter2D(rgb, -1, kernel, borderType=cv2.BORDER_CONSTANT)
        weight = cv2.filter2D(known, -1, kernel, borderType=cv2.BORDER_CONSTANT)
        new = (known == 0) & (weight > 0)
        rgb[new] = total[new] / weight[new][:, None]
        known[new] = 1
    return rgb


def cel_shade_icon(rgb: np.ndarray, line_width: float, ink_amount: float,
                   alpha: np.ndarray | None = None) -> np.ndarray:
    """
    Draw a small icon as a large one with smooth edges, a few flat tones and an ink outline. Black is transparent when
    no alpha channel is given. Returns RGBA.
    """
    rgb = rgb.astype(np.float32) / 255
    if alpha is None:
        shape = (rgb.max(axis=2) > 0).astype(np.float32)
        rgb, shape = fill_small_holes(rgb, shape)
        known = (rgb.max(axis=2) > 0).astype(np.float32) * shape
    else:
        shape = (alpha >= 128).astype(np.float32)
        known = shape
    rgb = extend_colors(rgb, known, 6)
    border = 2  # In case the icon touches the edges
    rgb = cv2.copyMakeBorder(rgb, border, border, border, border, cv2.BORDER_REPLICATE)
    shape = cv2.copyMakeBorder(shape, border, border, border, border, cv2.BORDER_CONSTANT)

    scale = ICON_SCALE * ICON_OVERSAMPLING
    h, w = shape.shape
    size = (w * scale, h * scale)
    inside = blur(cv2.resize(shape, size, interpolation=cv2.INTER_NEAREST), scale * 0.62) > 0.5

    # Merge the pixels into areas
    color = blur(cv2.resize(rgb, size, interpolation=cv2.INTER_NEAREST), scale * 0.42)
    color = np.clip(color * 255 + 0.5, 0, 255).astype(np.uint8)
    for _ in range(3):
        color = cv2.bilateralFilter(color, 0, 26, scale * 0.9)
    lab = cv2.cvtColor(color.astype(np.float32) / 255, cv2.COLOR_RGB2LAB)
    lightness = lab[..., 0] / 100
    light = 1.12 * lightness ** 0.86
    level = light * ICON_TONES
    tones = (np.floor(level) + smoothstep(0.34, 0.66, level - np.floor(level))) / ICON_TONES
    lab[..., 0] = np.clip(0.25 * light + 0.75 * tones, 0, 1) * 100
    lab[..., 1:] *= 1.22
    flat = np.clip(cv2.cvtColor(lab, cv2.COLOR_LAB2RGB), 0, 1)

    # Ink in the dark places, and around the icon
    crease = blur(lightness, scale * 1.1) - blur(lightness, scale * 0.35)
    crease = smoothstep(0.035, 0.11, crease) * (1 - smoothstep(0.3, 0.62, lightness)) * ink_amount
    flat *= 1 - 0.75 * crease[..., None]
    distance = (cv2.distanceTransform(inside.astype(np.uint8), cv2.DIST_L2, 5)
                - cv2.distanceTransform((~inside).astype(np.uint8), cv2.DIST_L2, 5))
    half_line = 0.5 * ICON_LINE * line_width * scale
    coverage = smoothstep(-half_line - 0.7, -half_line + 0.7, distance)
    outline = 1 - smoothstep(half_line * 0.4 - 1, half_line * 0.4 + 1, distance)
    flat = flat * (1 - outline[..., None]) + np.array(ICON_INK, np.float32) * outline[..., None]

    result = np.dstack([flat * coverage[..., None], coverage]).astype(np.float32)
    result = cv2.resize(result, (w * ICON_SCALE, h * ICON_SCALE), interpolation=cv2.INTER_AREA)
    border *= ICON_SCALE
    result = result[border:-border, border:-border]
    result[..., :3] /= np.maximum(result[..., 3:], 1e-4)
    return (np.clip(result, 0, 1) * 255 + 0.5).astype(np.uint8)


class BakedTexture:
    """Hands an image to convert_one() of the optimizer."""

    def __init__(self, data: bytes) -> None:
        self.data = data

    def read_bytes(self, src: str, inner: str) -> bytes:
        return self.data


def is_icon(rel_stem: str) -> bool:
    return rel_stem.endswith("[icon]") or rel_stem.startswith(ICON_PREFIXES)


def init_worker() -> None:
    global optimizer, reader
    cv2.setNumThreads(1)
    optimizer = load_optimizer()
    reader = optimizer.SourceReader()


def convert(rel_stem: str, src: str, inner: str, ext: str, args: argparse.Namespace, astcenc: str, tmp_root: str) -> int:
    """Convert one texture, returns the size of the new file."""
    raw_bytes = reader.read_bytes(src, inner)
    out_dir = Path(args.output) / OUTPUT_DIR
    out_path = out_dir / f"{rel_stem}.{args.format}"
    if is_icon(rel_stem):
        # Small, and compression would blur the outlines: always .png
        out_path = out_dir / f"{rel_stem}.png"
        im = Image.open(io.BytesIO(raw_bytes))
        alpha = None
        if ext != ".bmp":
            if im.mode not in ("RGBA", "LA", "PA") and "transparency" not in im.info:
                return 0
            rgba = np.asarray(im.convert("RGBA"))
            rgb, alpha = rgba[..., :3], rgba[..., 3]
            if alpha.min() == 255:
                return 0
        else:
            rgb = np.asarray(im.convert("RGB"))
        out_path.parent.mkdir(parents=True, exist_ok=True)
        icon = cel_shade_icon(rgb, args.line_width, args.ink, alpha)
        Image.fromarray(icon, "RGBA").save(out_path, optimize=True)
        return out_path.stat().st_size

    out_path.parent.mkdir(parents=True, exist_ok=True)

    image, has_alpha, _ = optimizer.prepare_image(raw_bytes, rel_stem, ext, MAX_SIZE, 0.0)

    is_model = os.path.basename(rel_stem).startswith(MODEL_PREFIXES) or "/interactive/" in rel_stem
    ink_amount = args.ink * (MODEL_INK if is_model else 1.0)
    result = Image.fromarray(cel_shade(np.asarray(image.convert("RGB")), args.line_width, ink_amount))
    if has_alpha:
        alpha = image.getchannel("A")
        if alpha.size != result.size:
            alpha = alpha.resize(result.size, Image.Resampling.BICUBIC)
        result.putalpha(alpha)

    png = io.BytesIO()
    result.save(png, format="PNG", compress_level=6 if args.format == "png" else 1)
    if args.format == "png":
        out_path.write_bytes(png.getvalue())
    else:
        optimizer.convert_one(rel_stem, "", "", ".png", BakedTexture(png.getvalue()), out_dir, astcenc,
                              args.opaque_block, args.alpha_block, args.quality, MAX_SIZE, 0.0,
                              False, 0, args.opaque_block, tmp_root)
    return out_path.stat().st_size


def main() -> int:
    tool = load_optimizer()
    blocks = sorted(tool.ASTC_GL_FORMATS.keys())
    parser = argparse.ArgumentParser(description="Draw the textures for the cel shading option of Arx Libertatis VR")
    parser.add_argument("inputs", nargs="+", help="Input directories or .zip archives (later overrides earlier)")
    parser.add_argument("-o", "--output", required=True, help=f"Output directory (will contain {OUTPUT_DIR}/)")
    parser.add_argument("--format", required=True, choices=("ktx", "png"),
                        help="ktx (ASTC) for Quest, png for the desktop")
    parser.add_argument("--line-width", type=float, default=1.0, help="Width of the lines (default: 1.0)")
    parser.add_argument("--ink", type=float, default=1.0, help="Darkness of the lines, 0 = no lines (default: 1.0)")
    parser.add_argument("--astcenc", default=None, help="Path to astcenc binary")
    parser.add_argument("--opaque-block", default="6x6", choices=blocks,
                        help="ASTC block size for opaque textures (default: 6x6)")
    parser.add_argument("--alpha-block", default="4x4", choices=blocks,
                        help="ASTC block size for alpha/cutout textures (default: 4x4)")
    parser.add_argument("--quality", default="medium", choices=("fastest", "fast", "medium", "thorough"),
                        help="astcenc quality preset (default: medium)")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="Parallel worker processes")
    args = parser.parse_args()

    astcenc = tool.find_astcenc(args.astcenc) if args.format == "ktx" else ""

    t0 = time.monotonic()
    textures, _ = tool.collect_inputs(args.inputs)
    jobs = []
    compressed = 0
    for rel_stem, (src, inner, ext) in sorted(textures.items()):
        if ext == ".ktx":
            if is_icon(rel_stem) or rel_stem.startswith("graph/obj3d/"):
                compressed += 1
            continue
        if is_icon(rel_stem):
            if ext not in (".bmp", ".png"):  # The others are not transparent and not used
                continue
        elif not rel_stem.startswith("graph/obj3d/"):
            continue
        jobs.append((rel_stem, src, inner, ext))
    if compressed:
        print(f"  Warning: ignored {compressed} .ktx textures, use the images they were made from")
    if not jobs:
        print("No graph/obj3d/ textures or icons found in the inputs", file=sys.stderr)
        return 1
    print(f"Drawing {len(jobs)} textures as {args.format}, {args.jobs} jobs")

    failed = 0
    skipped = 0
    size = 0
    with tempfile.TemporaryDirectory(prefix="arx-cel-") as tmp_root:
        with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs, initializer=init_worker) as pool:
            futures = {pool.submit(convert, *job, args, astcenc, tmp_root): job[0] for job in jobs}
            for done, future in enumerate(concurrent.futures.as_completed(futures), 1):
                try:
                    bytes_written = future.result()
                    if bytes_written == 0:
                        skipped += 1
                    size += bytes_written
                except Exception as e:  # Go on with the others, the game uses the original for this one
                    failed += 1
                    print(f"  Warning: could not convert {futures[future]}: {e!r}")
                if done % 100 == 0 or done == len(jobs):
                    print(f"  {done}/{len(jobs)} ({time.monotonic() - t0:.1f}s)...", flush=True)

    print(f"\nDone in {time.monotonic() - t0:.1f}s: {len(jobs) - failed - skipped} textures, {size / 1e6:.1f} MB"
          f" in {Path(args.output) / OUTPUT_DIR}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
