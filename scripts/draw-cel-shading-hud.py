#!/usr/bin/env python3
"""
Draw the interface images for the "Cel shading" video option: gauges, bags, containers, buttons, the purse and digits.

The images are drawn from scratch as ink lines and flat colors, nothing in them comes from the original game. The results
are in data/core/cel_shading/, run this script again after changing it:

  python3 scripts/draw-cel-shading-hud.py

The names and proportions are those of the original images. The game lays out the interface with the size of the originals,
these are SCALE times larger. All coordinates here are in pixels of the original images.

Requires Python 3.9+, Pillow, numpy and opencv-python(-headless).
"""

import argparse
import math
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

SCALE = 4  # Size of the results, relative to the original images
OVERSAMPLING = 4

INK = (16, 12, 16)

Points = np.ndarray


def noise(x: np.ndarray, y: np.ndarray, seed: float) -> np.ndarray:
    """Smooth noise from -1 to 1."""
    return (np.sin(x * 0.31 + y * 0.17 + seed * 1.7) + np.sin(x * -0.13 + y * 0.37 + seed * 2.9)
            + np.sin(x * 0.071 - y * 0.053 + seed * 4.1)) / 3


def points(*coordinates: tuple) -> Points:
    return np.array(coordinates, np.float64)


def subdivide(line: Points, closed: bool, step: float = 0.4) -> Points:
    """Points along straight lines."""
    ends = np.roll(line, -1, axis=0) if closed else line[1:]
    parts = []
    for a, b in zip(line, ends):
        count = max(1, int(np.hypot(*(b - a)) / step))
        parts.append(a + (b - a) * (np.arange(count) / count)[:, None])
    if not closed:
        parts.append(line[-1:])
    return np.concatenate(parts)


def curve(line: Points, closed: bool = False) -> Points:
    """A smooth curve through all points (Catmull-Rom)."""
    n = len(line)
    result = []
    for i in range(n if closed else n - 1):
        if closed:
            p0, p1, p2, p3 = (line[(i + k) % n] for k in (-1, 0, 1, 2))
        else:
            p0, p1, p2, p3 = (line[min(max(i + k, 0), n - 1)] for k in (-1, 0, 1, 2))
        t = np.linspace(0, 1, max(2, int(np.hypot(*(p2 - p1)) / 0.4)), endpoint=False)[:, None]
        result.append(0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t ** 2
                             + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3))
    if not closed:
        result.append(line[-1:])
    return np.concatenate(result)


def rounded(line: Points, radius: float) -> Points:
    """A polygon with round corners."""
    result = []
    n = len(line)
    for i in range(n):
        a, b, c = line[i - 1], line[i], line[(i + 1) % n]
        r = min(radius, np.hypot(*(a - b)) / 2, np.hypot(*(c - b)) / 2)
        start = b + (a - b) / np.hypot(*(a - b)) * r
        end = b + (c - b) / np.hypot(*(c - b)) * r
        t = np.linspace(0, 1, 9)[:, None]
        result.append((1 - t) ** 2 * start + 2 * t * (1 - t) * b + t ** 2 * end)
    return subdivide(np.concatenate(result), True)


def box(left: float, top: float, right: float, bottom: float, radius: float = 0) -> Points:
    line = points((left, top), (right, top), (right, bottom), (left, bottom))
    return rounded(line, radius) if radius else subdivide(line, True)


def ellipse(x: float, y: float, rx: float, ry: float, start: float = 0, end: float = 360) -> Points:
    angle = np.radians(np.linspace(start, end, max(12, int((rx + ry) * 4))))
    return np.stack([x + rx * np.cos(angle), y + ry * np.sin(angle)], axis=1)


def shade(color: tuple, factor: float) -> tuple:
    """Darker (< 1) or lighter (> 1), shadows are a bit cooler and lights a bit warmer."""
    r, g, b = color
    if factor < 1:
        return (r * factor, g * factor, b * (factor * 0.85 + 0.15))
    f = factor - 1
    return (r + (255 - r) * f, g + (245 - g) * f, b + (215 - b) * f * 0.9)


class Drawing:

    def __init__(self, width: int, height: int, seed: float = 0, wobble: float = 0.35):
        self.size = (width, height)
        self.k = SCALE * OVERSAMPLING
        self.color = np.zeros((height * self.k, width * self.k, 3), np.uint8)
        self.alpha = np.zeros((height * self.k, width * self.k), np.uint8)
        self.seed = seed
        self.wobble = wobble

    def _by_hand(self, line: Points) -> np.ndarray:
        """Nothing drawn by hand is straight. The same for all lines at a place, so that shapes and outlines fit."""
        x, y = line[:, 0], line[:, 1]
        moved = np.stack([x + noise(x, y, self.seed) * self.wobble, y + noise(y, x, self.seed + 5) * self.wobble], axis=1)
        return moved * self.k

    def mask(self, line: Points) -> np.ndarray:
        result = np.zeros_like(self.alpha)
        cv2.fillPoly(result, [np.round(self._by_hand(line) * 16).astype(np.int32)], 255, shift=4)
        return result

    def paint(self, mask: np.ndarray, color: tuple, opacity: float = 1) -> None:
        x, y, w, h = cv2.boundingRect(mask)
        if not w:
            return
        area = np.s_[y:y + h, x:x + w]
        where = mask[area] > 0
        old_color, old_alpha = self.color[area], self.alpha[area]
        if opacity >= 1:
            old_color[where] = np.round(color).astype(np.uint8)
            old_alpha[where] = 255
            return
        a = old_alpha[where].astype(np.float32)[:, None] / 255
        new = opacity + a * (1 - opacity)
        mixed = (np.array(color, np.float32) * opacity + old_color[where] * a * (1 - opacity)) / new
        old_color[where] = np.round(mixed).astype(np.uint8)
        old_alpha[where] = np.round(new[:, 0] * 255).astype(np.uint8)

    def fill(self, line: Points, color: tuple, opacity: float = 1, clip: np.ndarray = None) -> np.ndarray:
        mask = self.mask(line)
        if clip is not None:
            mask &= clip
        self.paint(mask, color, opacity)
        return mask

    def erase(self, line: Points) -> None:
        self.alpha[self.mask(line) > 0] = 0

    def stroke(self, line: Points, width: float, closed: bool = False, color: tuple = INK, opacity: float = 1,
               taper: float = 0, clip: np.ndarray = None) -> None:
        """A pen stroke: the width varies a bit, taper is the part at both ends where it gets thinner."""
        line = subdivide(line, closed, 0.2)
        at = self._by_hand(line)
        radius = 0.5 * width * self.k * (1 + 0.16 * noise(line[:, 0] * 1.6, line[:, 1] * 1.6, self.seed + 9))
        if taper and not closed:
            t = np.linspace(0, 1, len(line))
            radius *= np.clip(np.minimum(t, 1 - t) / taper, 0.12, 1) ** 0.7
        mask = np.zeros_like(self.alpha)
        for (x, y), r in zip(np.round(at).astype(int), np.maximum(np.round(radius), 1).astype(int)):
            cv2.circle(mask, (int(x), int(y)), int(r), 255, -1)
        if clip is not None:
            mask &= clip
        self.paint(mask, color, opacity)

    def hatch(self, line: Points, spacing: float, width: float = 0.55, angle: float = 55, color: tuple = INK,
              opacity: float = 0.75, clip: np.ndarray = None) -> None:
        """Parallel pen strokes inside a shape."""
        area = self.mask(line)
        if clip is not None:
            area &= clip
        dx, dy = math.cos(math.radians(angle)), -math.sin(math.radians(angle))
        low, high = line.min(axis=0), line.max(axis=0)
        center, reach = (low + high) / 2, np.hypot(*(high - low)) / 2
        for i, offset in enumerate(np.arange(-reach, reach, spacing)):
            middle = center + np.array([-dy, dx]) * (offset + 0.25 * math.sin(i * 2.4))
            ends = points(middle - np.array([dx, dy]) * reach, middle + np.array([dx, dy]) * reach)
            self.stroke(ends, width, color=color, opacity=opacity, clip=area)

    def stitches(self, line: Points, color: tuple, length: float = 3.2, gap: float = 2.2, width: float = 0.9) -> None:
        line = subdivide(line, False, 0.2)
        distance = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(line, axis=0).T))])
        for start in np.arange(gap, distance[-1] - length, length + gap):
            part = line[(distance >= start) & (distance <= start + length)]
            self.stroke(part + np.array([0.3, 0.5]), width + 0.5, color=INK, opacity=0.55)
            self.stroke(part, width, color=color)

    def rivet(self, x: float, y: float, radius: float, color: tuple) -> None:
        self.fill(ellipse(x, y, radius + 0.6, radius + 0.6), INK)
        self.fill(ellipse(x, y, radius, radius), color)
        self.fill(ellipse(x - radius * 0.3, y - radius * 0.3, radius * 0.4, radius * 0.4), shade(color, 1.6))

    def save(self, path: Path) -> None:
        width, height = self.size[0] * SCALE, self.size[1] * SCALE
        alpha = self.alpha.astype(np.float32) / 255
        premultiplied = np.dstack([self.color.astype(np.float32) * alpha[..., None], alpha])
        small = cv2.resize(premultiplied, (width, height), interpolation=cv2.INTER_AREA)
        alpha = small[..., 3]
        color = np.where(alpha[..., None] > 0, small[..., :3] / np.maximum(alpha[..., None], 1e-4), INK)
        result = np.dstack([color, alpha * 255])
        path.parent.mkdir(parents=True, exist_ok=True)
        Image.fromarray(np.clip(result + 0.5, 0, 255).astype(np.uint8), "RGBA").save(path, optimize=True)


def draw_slots(d: Drawing, left: float, top: float, columns: int, rows: int, color: tuple, radius: float = 4,
               line: float = 0.8) -> None:
    """The places for items, 32 pixels each."""
    for row in range(rows):
        for column in range(columns):
            x, y = left + column * 32, top + row * 32
            tone = 1 - 0.05 * ((column * 7 + row * 5) % 3)
            slot = box(x + 1.2, y + 1.2, x + 30.8, y + 30.8, radius)
            inside = d.fill(slot, shade(color, tone))
            # The light comes from the top left
            shadow = inside & ~d.mask(slot + np.array([2.4, 2.8]))
            d.paint(shadow, shade(color, tone * 0.72))
            d.stroke(slot, line, closed=True)
            d.stroke(points((x + 6, y + 30.4), (x + 26, y + 30.4)) + np.array([0, 1.1]), 0.6,
                     color=shade(color, 1.45), opacity=0.8, taper=0.3)


LEATHER = (134, 88, 52)
LEATHER_SLOT = (92, 62, 42)
THREAD = (232, 200, 142)
BRONZE = (206, 134, 62)
STEEL = (128, 138, 152)


def hero_inventory() -> Drawing:
    d = Drawing(562, 121, seed=1)
    outline = curve(points((12, 4.6), (30, 4), (150, 3), (280, 2.4), (410, 3), (530, 4), (549, 4.8), (556.6, 11), (557.6, 26),
                           (558.6, 60), (557.6, 95), (556.6, 110), (549, 116.8), (530, 117.6), (410, 118.2), (280, 118.8),
                           (150, 118.2), (30, 117.6), (11, 116.8), (3.4, 110), (2.4, 95), (3.4, 60), (2.4, 26),
                           (3.8, 11)), closed=True)
    bag = d.fill(outline, LEATHER)
    d.paint(bag & ~d.mask(outline + np.array([0, -3.4])), shade(LEATHER, 0.7))
    d.paint(bag & ~d.mask(outline + np.array([0, 1.6])), shade(LEATHER, 1.3))

    draw_slots(d, 7, 11, 16, 3, LEATHER_SLOT)

    d.stitches(points((14, 7.2), (280, 6.2), (516, 7)), THREAD)
    d.stitches(points((14, 112.6), (280, 113.6), (516, 112.8)), THREAD)

    # The flap, with the arrows for more bags on it
    flap = curve(points((524, 14), (530, 9), (546, 8), (554, 13), (555, 60), (554, 107), (546, 112), (530, 111.5),
                        (524, 107), (521.6, 60)), closed=True)
    d.fill(flap + np.array([-1.6, 1.2]), INK, 0.45, clip=bag)
    inside = d.fill(flap, shade(LEATHER, 1.14))
    d.paint(inside & ~d.mask(flap + np.array([-3, -3])), shade(LEATHER, 0.86))
    d.hatch(points((540, 92), (556, 76), (556, 113), (528, 113)), 2.6, clip=inside)
    d.stroke(flap, 1.2, closed=True)
    d.stitches(curve(points((526.5, 20), (525, 60), (526.5, 102))), THREAD)

    d.hatch(points((3, 118), (3, 100), (6.4, 104), (6.4, 111), (34, 113.5), (46, 118)), 2.2, clip=bag)
    d.hatch(points((440, 119), (470, 113.6), (521, 113.6), (521, 119)), 2.4, clip=bag)
    d.stroke(outline, 2, closed=True)
    return d


def hero_inventory_link() -> Drawing:
    d = Drawing(32, 32, seed=2)
    strap = box(6, -2, 26, 34)
    inside = d.fill(strap, LEATHER)
    d.fill(box(20.5, -2, 26, 34), shade(LEATHER, 0.72), clip=inside)
    d.fill(box(7, -2, 9.4, 34), shade(LEATHER, 1.3), clip=inside)
    d.stitches(points((11.6, -4), (11.6, 36)), THREAD)
    d.stitches(points((21, -4), (21, 36)), THREAD)
    for x in (6, 26):
        d.stroke(points((x, -2), (x, 34)), 1.8)
    return d


def arrow(up: bool) -> Drawing:
    d = Drawing(32, 32, seed=3 if up else 4, wobble=0.25)

    def turn(line: Points) -> Points:
        return line if up else np.array([32, 32]) - line

    shape = turn(rounded(points((16, 3), (28, 17.5), (20.6, 17.5), (20.6, 28.5), (11.4, 28.5), (11.4, 17.5), (4, 17.5)),
                         1.6))
    inside = d.fill(shape, BRONZE)
    d.paint(inside & ~d.mask(shape + np.array([-3, -1.8])), shade(BRONZE, 0.7))
    d.paint(inside & ~d.mask(shape + np.array([1.7, 1.5])), shade(BRONZE, 1.45))
    d.stroke(shape, 2, closed=True)
    return d


def button(symbol: str) -> Drawing:
    d = Drawing(16, 16, seed=6, wobble=0.12)
    paper = (240, 224, 188)
    red = (190, 42, 34)
    shape = curve(points((2.2, 2.4), (8, 1.6), (13.8, 2.4), (14, 8), (12, 12), (8, 14.6), (4, 12), (2, 8)), closed=True)
    inside = d.fill(shape, paper)
    d.paint(inside & ~d.mask(shape + np.array([-1.4, -1.2])), shade(paper, 0.78))
    if symbol == "close":
        lines = [points((5.2, 4.8), (10.8, 10.6)), points((10.8, 4.8), (5.2, 10.6))]
    else:
        lines = [points((4.8, 7.4), (8, 4.6), (11.2, 7.4)), points((4.8, 11), (8, 8.2), (11.2, 11))]
    for line in lines:
        d.stroke(line, 1.9, color=red)
    d.stroke(shape, 1.3, closed=True)
    return d


def purse() -> Drawing:
    d = Drawing(32, 32, seed=7, wobble=0.25)
    cloth = (196, 150, 82)
    gold = (246, 196, 62)
    neck = curve(points((11, 9.8), (8.4, 4.6), (11.8, 2.4), (14, 3.6), (16.4, 1.8), (19, 3.4), (22.4, 2.6), (24, 5.4),
                        (20.8, 9.8)), closed=True)
    d.fill(neck, shade(cloth, 0.85))
    d.stroke(neck, 1.4, closed=True)
    d.stroke(points((13.6, 5.4), (14.2, 9)), 0.9, taper=0.4)
    d.stroke(points((18.6, 5), (17.8, 9)), 0.9, taper=0.4)
    sack = curve(points((16, 9.4), (21.6, 10.4), (26.4, 16), (28.6, 23), (26, 28.8), (16, 30.2), (6, 28.8), (3.4, 23),
                        (5.6, 16), (10.4, 10.4)), closed=True)
    inside = d.fill(sack, cloth)
    d.paint(inside & ~d.mask(sack + np.array([-4.6, -2.6])), shade(cloth, 0.68))
    d.fill(ellipse(10.6, 18.4, 2.6, 4), shade(cloth, 1.45))
    for line in (points((13, 11.4), (11.4, 15)), points((16.4, 11.6), (16.4, 16)), points((19.6, 11.4), (21.6, 15.4))):
        d.stroke(line, 0.9, taper=0.5)
    d.stroke(sack, 1.7, closed=True)
    rope = rounded(points((9.8, 8.6), (22, 8.6), (22, 11), (9.8, 11)), 1.2)
    d.fill(rope, (150, 54, 40))
    d.stroke(rope, 1, closed=True)
    for x, y, r in ((21.4, 25.4, 4.6), (14.6, 26.6, 3.8)):
        coin = ellipse(x, y, r, r)
        inside = d.fill(coin, gold)
        d.paint(inside & ~d.mask(coin + np.array([-1.3, -1.3])), shade(gold, 0.74))
        d.stroke(ellipse(x, y, r * 0.5, r * 0.5, 160, 330), 0.8, color=shade(gold, 1.75), taper=0.2)
        d.stroke(coin, 1.2, closed=True)
    return d


def digits() -> Drawing:
    d = Drawing(128, 16, seed=0, wobble=0.0)
    shapes = (
        [ellipse(3, 4, 2.7, 3.9)],
        [points((1.3, 1.8), (3.5, 0.2), (3.5, 7.8)), points((1.4, 7.8), (5.4, 7.8))],
        [curve(points((0.6, 2.2), (1.4, 0.6), (3.2, 0.1), (5.2, 1.4), (4.8, 3.6), (2.4, 5.9), (0.5, 7.8))),
         points((0.5, 7.8), (5.6, 7.8))],
        [curve(points((0.7, 1), (2.8, 0.1), (5, 1.2), (4.7, 3), (2.6, 3.8))),
         curve(points((2.6, 3.8), (5.1, 4.6), (5.3, 6.6), (3.2, 8), (0.5, 7.1)))],
        [points((4.3, 7.9), (4.3, 0.1), (0.3, 5.6), (5.9, 5.6))],
        [points((5.2, 0.1), (1.1, 0.1), (0.8, 3.6)),
         curve(points((0.8, 3.6), (3, 3), (5.2, 4.2), (5.2, 6.5), (3.2, 8), (0.5, 7.2)))],
        [curve(points((4.9, 0.5), (2.6, 0.7), (0.9, 3), (0.5, 5.6), (1.6, 7.6), (3.6, 7.9), (5.4, 6.6), (5.1, 4.4),
                      (3.2, 3.6), (1, 4.8)))],
        [points((0.5, 0.1), (5.6, 0.1), (2.3, 7.9))],
        [ellipse(3, 2, 2.1, 1.9), ellipse(3, 5.9, 2.6, 2.1)],
        [curve(points((1.1, 7.5), (3.4, 7.3), (5.1, 5), (5.5, 2.4), (4.4, 0.4), (2.4, 0.1), (0.6, 1.4), (0.9, 3.6),
                      (2.8, 4.4), (5, 3.2)))],
    )
    for color, width in ((INK, 3.1), ((255, 250, 236), 1.35)):
        for digit, strokes in enumerate(shapes):
            for line in strokes:
                d.stroke(line * np.array([0.95, 0.92]) + np.array([digit * 11 + 1.5 + 2.1, 2.9]), width, color=color)
    return d


GAUGE = box(3.2, 4.2, 29.8, 75.8, 13)


def gauge_filled(color: tuple) -> Drawing:
    """The liquid, the game shows a part of it."""
    d = Drawing(33, 80, seed=8, wobble=0.2)
    inside = d.fill(GAUGE, color)
    d.paint(inside & ~d.mask(GAUGE + np.array([-7, -4])), shade(color, 0.72))
    d.paint(inside & ~d.mask(GAUGE + np.array([-3, -2])), shade(color, 0.52))
    d.fill(curve(points((7.4, 16), (12, 14.6), (12.6, 36), (12, 62), (8, 64), (6.8, 40)), closed=True), shade(color, 1.22),
           clip=inside)
    for x, y, r in ((17, 60, 1.6), (20.6, 48, 1.1), (15.8, 33, 1.3), (20, 22, 0.9), (17.6, 68, 1)):
        d.stroke(ellipse(x, y, r, r), 0.7, color=shade(color, 1.5))
    return d


def gauge_frame(symbol: str) -> Drawing:
    """The glass and its bronze frame, drawn over the liquid."""
    d = Drawing(33, 80, seed=8, wobble=0.2)
    glass = d.fill(GAUGE, (20, 18, 30), 0.3)
    d.fill(curve(points((8.6, 14.4), (12, 11.6), (12.8, 15), (12, 30), (9.4, 31), (8, 24)), closed=True), (255, 255, 255),
           0.8, clip=glass)
    d.fill(ellipse(10.2, 36.4, 1.5, 2.3), (255, 255, 255), 0.8, clip=glass)
    d.stroke(GAUGE, 4.6, closed=True)
    d.stroke(GAUGE, 2.5, closed=True, color=BRONZE)
    d.stroke(curve(points((8.4, 7.6), (4.6, 12), (2.9, 19), (2.9, 34), (2.9, 52))), 0.9, color=shade(BRONZE, 1.5), taper=0.2)
    d.stroke(ellipse(16.5, 62.8, 13.3, 13, 10, 80), 1.1, color=shade(BRONZE, 0.62), taper=0.2)
    # Fittings with a gem at the bottom that tells the gauges apart
    for y, side in ((4.6, 1), (75.4, -1)):
        cap = rounded(points((9, y - 2.9 * side), (24, y - 2.9 * side), (22, y + 2.7 * side), (11, y + 2.7 * side)), 1.6)
        inside = d.fill(cap, BRONZE)
        d.paint(inside & ~d.mask(cap + np.array([-2, -1.4])), shade(BRONZE, 0.68))
        d.stroke(cap, 1.2, closed=True)
    if symbol == "heart":
        color = (228, 44, 48)
        gem = curve(points((16.5, 72.6), (18.3, 70.4), (21, 70.8), (21.6, 73.4), (19.4, 76.2), (16.5, 78.8), (13.6, 76.2),
                           (11.4, 73.4), (12, 70.8), (14.7, 70.4)), closed=True)
    else:
        color = (72, 122, 246)
        gem = curve(points((16.5, 68.8), (18.4, 72), (20.6, 75), (19.6, 78), (16.5, 79.1), (13.4, 78), (12.4, 75),
                           (14.6, 72)), closed=True)
    inside = d.fill(gem, color)
    d.paint(inside & ~d.mask(gem + np.array([-1.5, -1.2])), shade(color, 0.66))
    d.fill(ellipse(14.6, 73.6, 0.9, 1.1), (255, 255, 255), clip=inside)
    d.stroke(gem, 1.1, closed=True)
    return d


def container(style: str) -> Drawing:
    """The insides of a container: 3 x 11 places, the item buttons are at the bottom."""
    d = Drawing(115, 378, seed=10 + len(style))
    edge = 107

    def wavy(amount: float, step: float) -> Points:
        """The outline, with an irregular right side."""
        ys = np.arange(6, 374, step)
        right = [(edge + 3 + amount * math.sin(y * 0.9) * math.cos(y * 0.23), y) for y in ys]
        return curve(points((1.6, 3.4), (30, 2.4), (70, 3.2), (edge, 2.6), *right, (edge, 375.4), (70, 374.8), (30, 375.6),
                            (1.6, 374.6), (1.4, 350), (2, 190), (1.4, 28)), closed=True)

    if style == "sack":
        color, slot = (182, 142, 88), (124, 92, 56)
        outline = wavy(0.9, 23)
    elif style == "corpse":
        color, slot = (134, 118, 118), (88, 74, 78)
        outline = wavy(3.4, 9)
    elif style == "rich":
        color, slot = (188, 48, 50), (122, 30, 40)
        outline = wavy(0.6, 40)
    elif style == "metal":
        color, slot = STEEL, (74, 82, 98)
        outline = box(1.4, 1.6, edge + 3, 376.4, 2)
    elif style == "chest":
        color, slot = STEEL, (150, 108, 62)
        outline = box(1.4, 1.6, edge + 3, 376.4, 2)
    else:
        color, slot = (158, 104, 72), (108, 68, 48)
        outline = rounded(points((1.4, 3), (34, 1.6), (35, 5), (67, 2), (68, 6), (edge + 2, 3), (edge + 3, 372), (68, 376),
                                 (67, 373), (35, 376.4), (34, 373), (1.4, 375)), 1)

    body = d.fill(outline, color)
    d.paint(body & ~d.mask(outline + np.array([-3, -2.6])), shade(color, 0.68))
    d.paint(body & ~d.mask(outline + np.array([1.4, 1.6])), shade(color, 1.35))

    draw_slots(d, 2, 13, 3, 11, slot, radius=2 if style in ("metal", "chest", "wood") else 4.5)

    if style in ("sack", "corpse", "rich"):
        thread = {"sack": (112, 70, 44), "corpse": (58, 50, 56), "rich": (250, 206, 84)}[style]
        d.stitches(points((103, 8), (102.4, 190), (103, 370)), thread, width=1.1)
        d.stitches(points((4, 8.2), (98, 7.8)), thread, width=1.1)
        d.stitches(points((4, 370.4), (98, 370)), thread, width=1.1)
    if style == "sack":
        for y in range(40, 360, 72):  # Laces
            lace = curve(points((100, y - 9), (106, y - 5), (108, y + 5), (102, y + 10)))
            d.stroke(lace, 3, taper=0.15)
            d.stroke(lace, 1.5, color=THREAD, taper=0.15)
    elif style == "corpse":
        for y in (70, 168, 236, 330):  # Tears
            tear = curve(points((edge + 6, y - 6), (edge - 2, y - 3), (edge - 7, y), (edge - 1, y + 3), (edge + 6, y + 5)))
            d.erase(tear)
            d.stroke(tear[2:-2], 1.4, clip=body)
        d.hatch(points((96, 250), (112, 236), (112, 325), (98, 316)), 2.6, clip=body & ~d.mask(box(2, 13, 98, 365)))
    elif style == "rich":
        gold = (246, 196, 62)
        tab = rounded(points((96, 176), (113, 178), (113, 200), (96, 202)), 4)
        inside = d.fill(tab, color)
        d.paint(inside & ~d.mask(tab + np.array([-2, -2.4])), shade(color, 0.68))
        d.stroke(tab, 1.4, closed=True)
        knob = ellipse(105.4, 189, 5.4, 5.4)
        inside = d.fill(knob, gold)
        d.paint(inside & ~d.mask(knob + np.array([-1.8, -1.8])), shade(gold, 0.7))
        d.fill(ellipse(103.8, 187.2, 1.5, 1.5), (255, 252, 230))
        d.stroke(knob, 1.3, closed=True)
    elif style in ("metal", "chest"):
        for y in range(13, 366, 32):
            d.rivet(104, y, 1.7, shade(STEEL, 0.9))
        for x in (18, 50, 82):
            d.rivet(x, 7.4, 1.7, shade(STEEL, 0.9))
            d.rivet(x, 370.8, 1.7, shade(STEEL, 0.9))
        if style == "chest":  # Boards
            for row in range(11):
                for column in range(3):
                    x, y = 2 + column * 32, 13 + row * 32
                    d.stroke(points((x + 3, y + 16 + (column + row) % 3), (x + 29, y + 16 + (column + 2 * row) % 3)), 0.6,
                             color=shade(slot, 0.55), taper=0.2)
        d.hatch(points((100, 300), (110, 290), (110, 377), (60, 377), (70, 367), (100, 367)), 2.4, clip=body)
    else:
        for y in range(29, 365, 64):  # Nails and grain
            d.rivet(103.6, y, 1.3, STEEL)
            grain = curve(points((101, y + 10), (103.4, y + 22), (102, y + 36), (104.4, y + 50)))
            d.stroke(grain, 0.7, taper=0.4)
            d.stroke(grain + np.array([3.4, 5]), 0.6, taper=0.4)

    d.stroke(outline, 2, closed=True)
    return d


def main() -> None:
    parser = argparse.ArgumentParser(description="Draw the interface images for the cel shading option")
    parser.add_argument("-o", "--output", type=Path, default=Path(__file__).resolve().parent.parent / "data" / "core",
                        help="Data directory (default: data/core of the source tree)")
    args = parser.parse_args()

    blue = (62, 104, 232)
    white = (232, 232, 232)  # Colored by the game
    images = {
        "bars/empty_gauge_red": lambda: gauge_frame("heart"),
        "bars/filled_gauge_red": lambda: gauge_filled(white),
        "bars/empty_gauge_blue": lambda: gauge_frame("drop"),
        "bars/filled_gauge_blue": lambda: gauge_filled(blue),
        "font/font10x10_inventory": digits,
        "inventory/gold": purse,
        "inventory/hero_inventory": hero_inventory,
        "inventory/hero_inventory_link": hero_inventory_link,
        "inventory/ingame_inventory": lambda: container("sack"),
        "inventory/ingame_inventory_chest": lambda: container("chest"),
        "inventory/ingame_inventory_chest_metal": lambda: container("metal"),
        "inventory/ingame_inventory_corpse": lambda: container("corpse"),
        "inventory/ingame_inventory_rich": lambda: container("rich"),
        "inventory/ingame_inventory_wood": lambda: container("wood"),
        "inventory/inv_close": lambda: button("close"),
        "inventory/inv_pick": lambda: button("pick"),
        "inventory/scroll_down": lambda: arrow(False),
        "inventory/scroll_up": lambda: arrow(True),
    }
    for name, draw in images.items():
        path = args.output / "cel_shading" / "graph" / "interface" / f"{name}.png"
        draw().save(path)
        print(f"{path} ({path.stat().st_size // 1024} KB)")


if __name__ == "__main__":
    main()
