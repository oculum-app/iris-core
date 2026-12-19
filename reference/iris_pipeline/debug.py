"""Debug renders: segmentation overlay and the unwrapped strip with detections."""
import os

import cv2
import numpy as np


def overlay(seg):
    img = seg.crop.copy()
    for c, col in ((seg.iris, (0, 255, 0)), (seg.pupil, (0, 0, 255))):
        cv2.circle(img, (int(c.cx), int(c.cy)), int(c.r), col, 2)
    tint = img.copy()
    tint[seg.valid == 0] = (tint[seg.valid == 0] * 0.4).astype(np.uint8)
    return tint


def strip_view(strip, valid, eye_pp):
    H, W = valid.shape
    img = strip.copy()
    img[valid == 0] = (img[valid == 0] * 0.35).astype(np.uint8)
    for h in range(1, 12):
        x = int(h / 12 * W)
        cv2.line(img, (x, 0), (x, 6), (255, 255, 255), 1)
    col = eye_pp.get("collarette", {})
    if col.get("detected"):
        y = int(col["rho"] * H)
        cv2.line(img, (0, y), (W, y), (0, 255, 255), 1)
    for lac in eye_pp.get("lacunae", []):
        x = int(((lac["clock"] % 12) * 30) / 360 * W)
        y = int((lac["zone"] - 0.5) / 7 * H)
        cv2.circle(img, (x, y), 6, (0, 0, 255), 1)
    for sp in eye_pp.get("pigment_spots", []):
        x = int(((sp["clock"] % 12) * 30) / 360 * W)
        y = int((sp["zone"] - 0.5) / 7 * H)
        cv2.circle(img, (x, y), 6, (255, 0, 255), 1)
    return img


def save_debug(results, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    for r in results:
        if not r.debug.get("seg"):
            continue
        cv2.imwrite(os.path.join(out_dir, f"{r.side}_overlay.png"), overlay(r.debug["seg"]))
        cv2.imwrite(os.path.join(out_dir, f"{r.side}_strip.png"),
                    strip_view(r.debug["strip"], r.debug["valid"], r.passport))
