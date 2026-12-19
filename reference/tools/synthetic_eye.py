"""Synthetic eye close-ups with KNOWN features, used as golden tests.

The iris texture is painted directly in strip coordinates (theta, rho), so the
ground truth (clock, zone) of every lacuna, spot and ring is exact. The same
images + expected passports are what the iOS / Android ports must reproduce.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import zlib

import cv2
import numpy as np

W_STRIP, H_STRIP = 2048, 256

DEFAULT_TRUTH = {
    "outer_bgr": [150, 135, 115], "inner_bgr": [60, 120, 175], "fiber_strength": 9,
    "central_heterochromia": True,
    "collarette_rho": 0.33,
    "lacunae": [{"clock": 2.5, "rho": 0.50, "w_deg": 9, "h": 0.10},
                {"clock": 7.0, "rho": 0.64, "w_deg": 12, "h": 0.09},
                {"clock": 10.0, "rho": 0.52, "w_deg": 8, "h": 0.12}],
    "pigment_spots": [{"clock": 4.0, "rho": 0.80, "r_deg": 2.2},
                      {"clock": 8.5, "rho": 0.70, "r_deg": 2.0}],
    "nerve_rings": [{"rho": 0.76, "from_deg": 40, "to_deg": 140},
                    {"rho": 0.86, "from_deg": 200, "to_deg": 320}],
    "radii_solaris": [{"clock": 11.0, "rho0": 0.08, "rho1": 0.70}],
}


VARIANTS = {
    # blue iris, amber centre, 3 lacunae + 2 spots + rings + 1 radius
    "blue_mixed": {**DEFAULT_TRUTH, "expect": {"base_color": "blue", "heterochromia": True, "lacunae": 3,
                                               "pigment_spots": 2, "nerve_rings": 2, "radii_solaris": 1}},
    # brown iris, smooth radial fibres only -> Stream
    "brown_stream": {"outer_bgr": [40, 75, 120], "inner_bgr": [40, 75, 120], "fiber_strength": 14,
                     "central_heterochromia": False, "collarette_rho": 0.35, "lacunae": [],
                     "pigment_spots": [], "nerve_rings": [], "radii_solaris": [],
                     "expect": {"base_color": "brown", "heterochromia": False, "lacunae": 0,
                                "pigment_spots": 0, "rayid_type": "stream"}},
    # green iris with many pigment spots -> Jewel
    "green_jewel": {"outer_bgr": [95, 140, 120], "inner_bgr": [95, 140, 120], "fiber_strength": 8,
                    "central_heterochromia": False, "collarette_rho": 0.33, "lacunae": [],
                    "pigment_spots": [{"clock": c, "rho": r, "r_deg": 2.0} for c, r in
                                      [(1.0, 0.6), (3.5, 0.75), (5.0, 0.55), (8.0, 0.8), (9.5, 0.65)]],
                    "nerve_rings": [], "radii_solaris": [],
                    "expect": {"base_color": "green", "pigment_spots": 5, "lacunae": 0,
                               "rayid_type": "jewel"}},
    # gray-blue iris with 5 lacunae -> Flower
    "gray_flower": {"outer_bgr": [140, 132, 122], "inner_bgr": [140, 132, 122], "fiber_strength": 7,
                    "central_heterochromia": False, "collarette_rho": 0.33,
                    "lacunae": [{"clock": c, "rho": r, "w_deg": 10, "h": 0.11} for c, r in
                                [(1.0, 0.55), (3.0, 0.62), (5.5, 0.5), (8.0, 0.6), (10.5, 0.55)]],
                    "pigment_spots": [], "nerve_rings": [], "radii_solaris": [],
                    "expect": {"lacunae": 5, "pigment_spots": 0, "rayid_type": "flower"}},
}


def paint_strip(truth: dict, seed: int = 0) -> np.ndarray:
    rng = np.random.default_rng(seed)
    W, H = W_STRIP, H_STRIP
    rho = (np.arange(H)[:, None] + 0.5) / H * np.ones((1, W))
    th = (np.arange(W)[None, :] + 0.5) / W * 360 * np.ones((H, 1))
    outer = np.array(truth["outer_bgr"], np.float32)
    inner = np.array(truth["inner_bgr"], np.float32)
    c_rho = truth["collarette_rho"]
    t = np.clip((rho - (c_rho - 0.04)) / 0.08, 0, 1)[..., None]
    img = inner * (1 - t) + outer * t if truth["central_heterochromia"] else outer * np.ones_like(t)
    # radial fibres: random per-column brightness, smooth along rho
    fib = rng.normal(0, 1, (1, W)).astype(np.float32)
    fib = cv2.GaussianBlur(fib, (0, 0), sigmaX=1.2)
    fib = fib / (fib.std() + 1e-6) * truth["fiber_strength"]
    img = img + fib[..., None] * np.ones((H, 1, 1)) * (0.6 + 0.4 * rho[..., None])
    # collarette ridge (zig-zag, brighter)
    zz = c_rho + 0.015 * np.sin(np.deg2rad(th) * 14)
    ridge = np.exp(-((rho - zz) / 0.012) ** 2)
    img += ridge[..., None] * 30
    # limbus darkening
    img *= (1 - 0.45 * np.clip((rho - 0.9) / 0.1, 0, 1))[..., None]

    def deg2x(d):
        return d / 360 * W

    for lac in truth["lacunae"]:
        cx, cy = deg2x((lac["clock"] % 12) * 30), lac["rho"] * H
        axes = (int(deg2x(lac["w_deg"]) / 2), int(lac["h"] * H / 2))
        m = np.zeros((H, W), np.float32)
        cv2.ellipse(m, (int(cx), int(cy)), axes, 0, 0, 360, 1.0, -1)
        m = cv2.GaussianBlur(m, (0, 0), 2)
        img *= (1 - 0.45 * m)[..., None]
    for sp in truth["pigment_spots"]:
        cx, cy = deg2x((sp["clock"] % 12) * 30), sp["rho"] * H
        m = np.zeros((H, W), np.float32)
        cv2.circle(m, (int(cx), int(cy)), int(deg2x(sp["r_deg"])), 1.0, -1)
        m = cv2.GaussianBlur(m, (0, 0), 1.5)
        img = img * (1 - m[..., None]) + np.array([30, 95, 190], np.float32) * m[..., None]
    for ring in truth["nerve_rings"]:
        m = np.zeros((H, W), np.float32)
        x0, x1, y = int(deg2x(ring["from_deg"])), int(deg2x(ring["to_deg"])), int(ring["rho"] * H)
        cv2.line(m, (x0, y), (x1, y), 1.0, 3)
        m = cv2.GaussianBlur(m, (0, 0), 1.5)
        img *= (1 - 0.35 * m)[..., None]
    for rs in truth["radii_solaris"]:
        m = np.zeros((H, W), np.float32)
        x = int(deg2x((rs["clock"] % 12) * 30))
        cv2.line(m, (x, int(rs["rho0"] * H)), (x, int(rs["rho1"] * H)), 1.0, 3)
        m = cv2.GaussianBlur(m, (0, 0), 1.2)
        img *= (1 - 0.4 * m)[..., None]
    return np.clip(img, 0, 255).astype(np.uint8)


def render_eye(strip: np.ndarray, size=1200, iris_r=260, pupil_ratio=0.32, center=None,
               roll_deg=0.0, seed=0, noise=4.0, blur=1.0, lid_top=0.78, lid_bottom=0.92) -> np.ndarray:
    rng = np.random.default_rng(seed)
    cx, cy = center or (size / 2, size / 2)
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    dx, dy = xx - cx, yy - cy
    r = np.sqrt(dx ** 2 + dy ** 2)
    th = (np.degrees(np.arctan2(dx, -dy)) - roll_deg) % 360
    pr = pupil_ratio * iris_r
    rho = (r - pr) / (iris_r - pr)
    H, W = strip.shape[:2]
    mx = (th / 360 * W - 0.5).astype(np.float32)
    my = (rho * H - 0.5).astype(np.float32)
    iris = cv2.remap(strip, mx, my, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE).astype(np.float32)
    img = np.empty((size, size, 3), np.float32)
    img[:] = (120, 150, 205)                                   # skin
    # almond eye opening
    eye = ((dx / (iris_r * 2.6)) ** 2 + (dy / (iris_r * 1.25)) ** 2) <= 1
    upper = dy < -lid_top * iris_r * (1 - (dx / (iris_r * 2.6)) ** 2)
    lower = dy > lid_bottom * iris_r * 1.1 * (1 - (dx / (iris_r * 2.6)) ** 2)
    opening = eye & ~upper & ~lower
    img[opening] = (222, 228, 238)                             # sclera
    in_iris = opening & (r <= iris_r)
    img[in_iris] = iris[in_iris]
    img[opening & (r <= pr)] = (18, 16, 16)                    # pupil
    # eyelid edge/lashes
    edge = (eye & (upper | lower)).astype(np.uint8)
    edge = cv2.morphologyEx(edge, cv2.MORPH_GRADIENT, np.ones((7, 7), np.uint8)) > 0
    img[edge & ~opening] = (40, 45, 60)
    # specular highlight
    gx, gy = cx - 0.45 * iris_r, cy - 0.35 * iris_r
    cv2.circle(img, (int(gx), int(gy)), int(0.06 * iris_r), (255, 255, 255), -1)
    img = cv2.GaussianBlur(img, (0, 0), blur)
    img += rng.normal(0, noise, img.shape).astype(np.float32)
    # warm room light cast, to be removed by sclera white balance
    img *= np.array([0.88, 0.97, 1.08], np.float32)
    return np.clip(img, 0, 255).astype(np.uint8)


def make_variant(out_dir, name, frames=5, iris_r=260):
    truth = VARIANTS[name]
    strip = paint_strip(truth, seed=zlib.crc32(name.encode()) % 1000)
    rng = np.random.default_rng(1)
    paths = []
    for i in range(frames):
        jitter = rng.uniform(-8, 8, 2)
        img = render_eye(strip, iris_r=iris_r, center=(600 + jitter[0], 600 + jitter[1]),
                         roll_deg=float(rng.uniform(-3, 3)), seed=i)
        p = os.path.join(out_dir, f"{name}_r{iris_r}_{i}.jpg")
        cv2.imwrite(p, img, [cv2.IMWRITE_JPEG_QUALITY, 92])
        paths.append(p)
    json.dump(truth, open(os.path.join(out_dir, f"{name}_truth.json"), "w"), indent=2)
    return paths


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out_dir")
    ap.add_argument("--variant", default="all", choices=["all", *VARIANTS])
    ap.add_argument("--frames", type=int, default=5)
    ap.add_argument("--iris-r", type=int, default=260)
    a = ap.parse_args()
    os.makedirs(a.out_dir, exist_ok=True)
    names = list(VARIANTS) if a.variant == "all" else [a.variant]
    for n in names:
        make_variant(a.out_dir, n, a.frames, a.iris_r)
    print("wrote", names, "to", a.out_dir)


if __name__ == "__main__":
    main()
