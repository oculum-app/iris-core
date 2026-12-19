"""Circle fitting shared by localisation and segmentation (Daugman operator)."""
from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np


@dataclass
class Circle:
    cx: float
    cy: float
    r: float

    def scaled(self, s: float) -> "Circle":
        return Circle(self.cx * s, self.cy * s, self.r * s)


def _sample(img: np.ndarray, xs: np.ndarray, ys: np.ndarray) -> np.ndarray:
    """Bilinear sampling (same as cv2.remap / a GPU texture fetch)."""
    xs = xs.astype(np.float32)
    ys = ys.astype(np.float32)
    flat_x, flat_y = xs.reshape(1, -1), ys.reshape(1, -1)
    v = cv2.remap(img, flat_x, flat_y, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    return v.reshape(xs.shape)


def _thetas(sectors_deg, n=48):
    th = []
    for a, b in sectors_deg:
        th.append(np.linspace(np.deg2rad(a), np.deg2rad(b), n, endpoint=False))
    return np.concatenate(th)


def _daugman_pass(gray, c0: Circle, center_range, r_range, sectors, step, stride):
    th = _thetas(sectors)
    sin_t, cos_t = np.sin(th), -np.cos(th)          # theta=0 -> 12 o'clock
    radii = np.arange(max(1.0, r_range[0]), r_range[1], step, dtype=np.float32)
    d = max(0, int(round(center_range)))
    best = (-1e9, c0)
    for dy in range(-d, d + 1, stride):
        for dx in range(-d, d + 1, stride):
            cx, cy = c0.cx + dx, c0.cy + dy
            xs = cx + radii[:, None] * sin_t[None, :]
            ys = cy + radii[:, None] * cos_t[None, :]
            prof = _sample(gray, xs, ys).mean(axis=1)
            der = np.diff(prof) / step
            der = cv2.GaussianBlur(der.reshape(-1, 1).astype(np.float32), (1, 5), 1.0).ravel()
            i = int(np.argmax(der))
            if der[i] > best[0]:
                best = (float(der[i]), Circle(cx, cy, float(radii[i] + step / 2)))
    return best[1], best[0]


def daugman(gray: np.ndarray, c0: Circle, center_range: float, r_range: tuple, sectors):
    """Integro-differential operator: max over (x, y, r) of the blurred radial
    derivative of the mean circular intensity. Coarse grid, then a fine pass.
    Returns (Circle, edge strength in grey levels per px)."""
    stride = max(1, int(round(center_range)) // 4)
    c, _ = _daugman_pass(gray, c0, center_range, r_range, sectors, 1.0, stride)
    return _daugman_pass(gray, c, stride, (c.r - 3, c.r + 3), sectors, 0.5, 1)


