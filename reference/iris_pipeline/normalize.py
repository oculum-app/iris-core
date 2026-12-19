"""Step 5: colour calibration on the sclera + Daugman rubber-sheet unwrapping.

Strip layout (the "map" every feature is measured on):
  x = angle theta, 0..360 deg, x=0 at 12 o'clock, clockwise as seen on a
      non-mirrored photo (rear camera). Front-camera frames must be flipped first.
  y = rho, 0 at the pupil border, 1 at the limbus.
On the phone this is one cv2.remap / one GPU texture lookup.
"""
from __future__ import annotations

import cv2
import numpy as np

from . import config as C
from .segment import Segmentation


def sclera_white_balance(seg: Segmentation) -> tuple[np.ndarray, dict]:
    """Use the white of the eye as the white reference. Returns (balanced crop, info)."""
    crop = seg.crop
    h, w = crop.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    dx, dy = xx - seg.iris.cx, yy - seg.iris.cy
    rr = np.sqrt(dx * dx + dy * dy) / seg.iris.r
    ang = (np.degrees(np.arctan2(dx, -dy)) + 360) % 360
    lateral = ((ang > 50) & (ang < 130)) | ((ang > 230) & (ang < 310))
    cand = (rr > 1.12) & (rr < 1.45) & lateral
    hsv = cv2.cvtColor(crop, cv2.COLOR_BGR2HSV)
    cand &= (hsv[..., 1] < 70) & (hsv[..., 2] < C.GLARE_V)
    if cand.sum() < 150:
        return crop, {"method": "none", "reason": "sclera_not_visible"}
    v = hsv[..., 2][cand]
    bright = cand & (hsv[..., 2] >= np.percentile(v, 60))
    med = np.median(crop[bright].astype(np.float32), axis=0)          # B, G, R
    gains = np.clip(med.mean() / np.maximum(med, 1), 0.6, 1.6)
    out = np.clip(crop.astype(np.float32) * gains[None, None, :], 0, 255).astype(np.uint8)
    return out, {"method": "sclera", "gains_bgr": [round(float(g), 3) for g in gains],
                 "sclera_px": int(bright.sum())}


def unwrap_maps(seg: Segmentation, size: tuple[int, int]):
    W, H = size
    th = (np.arange(W, dtype=np.float32) + 0.5) / W * 2 * np.pi
    rho = (np.arange(H, dtype=np.float32) + 0.5) / H
    s, c = np.sin(th)[None, :], -np.cos(th)[None, :]
    px, py = seg.pupil.cx + seg.pupil.r * s, seg.pupil.cy + seg.pupil.r * c
    ix, iy = seg.iris.cx + seg.iris.r * s, seg.iris.cy + seg.iris.r * c
    r = rho[:, None]
    map_x = ((1 - r) * px + r * ix).astype(np.float32)
    map_y = ((1 - r) * py + r * iy).astype(np.float32)
    return map_x, map_y


def unwrap(seg: Segmentation, image: np.ndarray, size: tuple[int, int]):
    mx, my = unwrap_maps(seg, size)
    strip = cv2.remap(image, mx, my, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    valid = cv2.remap(seg.valid, mx, my, cv2.INTER_NEAREST, borderMode=cv2.BORDER_CONSTANT, borderValue=0)
    return strip, valid


def strip_eyelid_mask(strip_bgr: np.ndarray, valid: np.ndarray) -> np.ndarray:
    """Fallback eyelid/lash detector for close-ups without landmarks.
    For every column in the upper and lower sectors walk from the limbus inwards
    while the pixel does not look like iris (colour far from the iris median,
    or lash-dark). Returns an updated valid mask."""
    H, W = valid.shape
    lab = cv2.cvtColor(strip_bgr, cv2.COLOR_BGR2Lab).astype(np.float32)
    lab[..., 0] *= 100.0 / 255.0
    lab[..., 1:] -= 128.0
    cols = np.arange(W)
    deg = (cols + 0.5) / W * 360
    lateral = ((deg > 60) & (deg < 120)) | ((deg > 240) & (deg < 300))
    ref_px = lab[int(0.3 * H):int(0.7 * H)][:, lateral].reshape(-1, 3)
    ref = np.median(ref_px, axis=0)
    de = np.linalg.norm(lab - ref[None, None, :], axis=2)
    de = cv2.blur(de, (9, 3))
    bad = (de > 28) | (lab[..., 0] < 12)
    depth = np.zeros(W, np.int32)
    for j in cols:
        if lateral[j]:
            continue
        i = H - 1
        while i > 0 and bad[i, j]:
            i -= 1
        depth[j] = H - 1 - i
    depth = np.minimum(depth, 255).astype(np.uint8).reshape(1, -1)
    depth = cv2.medianBlur(depth, 5).ravel().astype(np.int32)
    out = valid.copy()
    for j in cols:
        if depth[j] > 2:
            out[H - int(depth[j]):, j] = 0
    return out


def align_rotation(ref: np.ndarray, strip: np.ndarray) -> int:
    """Circular shift (in columns) that best aligns `strip` to `ref` (frame fusion
    must undo small head roll between frames)."""
    a = cv2.cvtColor(ref, cv2.COLOR_BGR2GRAY).astype(np.float32).mean(axis=0)
    b = cv2.cvtColor(strip, cv2.COLOR_BGR2GRAY).astype(np.float32).mean(axis=0)
    a, b = a - a.mean(), b - b.mean()
    corr = np.fft.irfft(np.fft.rfft(a) * np.conj(np.fft.rfft(b)), n=a.size)
    shift = int(np.argmax(corr))
    max_shift = a.size // 24                      # +-15 degrees
    if min(shift, a.size - shift) > max_shift:
        return 0
    return shift


def fuse(strips: list[np.ndarray], valids: list[np.ndarray]):
    """Median of aligned strips, ignoring invalid pixels."""
    if len(strips) == 1:
        return strips[0], valids[0]
    ref = strips[0]
    stack, vstack = [], []
    for s, v in zip(strips, valids):
        k = align_rotation(ref, s)
        stack.append(np.roll(s, k, axis=1).astype(np.float32))
        vstack.append(np.roll(v, k, axis=1) > 0)
    stack = np.stack(stack)                       # N,H,W,3
    vstack = np.stack(vstack)                     # N,H,W
    masked = np.where(vstack[..., None], stack, np.nan)
    import warnings
    with warnings.catch_warnings(), np.errstate(all="ignore"):
        warnings.simplefilter("ignore", RuntimeWarning)
        med = np.nanmedian(masked, axis=0)
    valid = vstack.sum(axis=0) >= max(1, len(strips) // 2)
    med = np.where(np.isnan(med), np.median(stack, axis=0), med)
    return np.clip(med, 0, 255).astype(np.uint8), valid.astype(np.uint8) * 255
