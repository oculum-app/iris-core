"""Steps 2 + 4: crop, quality gate, precise segmentation, occlusion masks.

Everything here is plain OpenCV + array math, so it ports 1:1 to the shared
C++/OpenCV core (or to vImage/Accelerate on iOS and OpenCV-Android on Android).
The classic Daugman segmenter can later be swapped for a small U-Net
(Core ML / LiteRT) behind the same `segment()` signature.
"""
from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np

from . import config as C
from .circles import Circle, daugman
from .localize import EyeLocation


@dataclass
class Segmentation:
    side: str
    crop: np.ndarray          # BGR crop around the iris (<= CROP_MAX_SIDE)
    crop_scale: float         # crop px per source px
    pupil: Circle             # in crop px
    iris: Circle              # in crop px
    valid: np.ndarray         # uint8 mask in crop px: 255 = usable iris texture
    iris_diameter_src: float  # in source-frame px (decides analysis level)
    quality: dict


# ---------------------------------------------------------------- helpers
def crop_eye(image_bgr: np.ndarray, eye: EyeLocation):
    side = C.CROP_SCALE * 2.0 * eye.r
    out = int(min(round(side), C.CROP_MAX_SIDE))
    s = out / side
    # affine: src -> crop (scale around the iris centre), borders replicated
    M = np.array([[s, 0, out / 2 - s * eye.cx], [0, s, out / 2 - s * eye.cy]], dtype=np.float64)
    crop = cv2.warpAffine(image_bgr, M, (out, out), flags=cv2.INTER_AREA if s < 1 else cv2.INTER_LINEAR,
                          borderMode=cv2.BORDER_REPLICATE)
    return crop, s, M


def glare_mask(bgr: np.ndarray) -> np.ndarray:
    hsv = cv2.cvtColor(bgr, cv2.COLOR_BGR2HSV)
    m = ((hsv[..., 2] >= C.GLARE_V) & (hsv[..., 1] <= C.GLARE_S)).astype(np.uint8) * 255
    return cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5)))


def ring_mask(shape, pupil: Circle, iris: Circle) -> np.ndarray:
    m = np.zeros(shape[:2], np.uint8)
    cv2.circle(m, (int(round(iris.cx)), int(round(iris.cy))), int(round(iris.r)), 255, -1)
    cv2.circle(m, (int(round(pupil.cx)), int(round(pupil.cy))), int(round(pupil.r)), 0, -1)
    return m


def sharpness(gray256: np.ndarray) -> float:
    return float(cv2.Laplacian(gray256, cv2.CV_64F).var())


# ---------------------------------------------------------------- main
def segment(image_bgr: np.ndarray, eye: EyeLocation) -> Segmentation:
    """Two passes at most: if the refined iris radius/centre differs a lot from the
    rough estimate (typical for the Hough path), re-crop around the refined circle."""
    wide = eye.source != "mediapipe"
    seg = _segment_once(image_bgr, eye, wide)
    src_r = seg.iris.r / seg.crop_scale
    if abs(src_r - eye.r) / eye.r > 0.12:
        cx = eye.cx + (seg.iris.cx - seg.crop.shape[1] / 2) / seg.crop_scale
        cy = eye.cy + (seg.iris.cy - seg.crop.shape[0] / 2) / seg.crop_scale
        eye2 = EyeLocation(eye.side, cx, cy, src_r, eye.eyelid_polygon, eye.source, eye.extra)
        seg = _segment_once(image_bgr, eye2, False)
    return seg


def _segment_once(image_bgr: np.ndarray, eye: EyeLocation, wide: bool) -> Segmentation:
    crop, s, M = crop_eye(image_bgr, eye)
    S = crop.shape[0]
    k = C.SEG_SIZE / S                                   # crop -> seg scale
    seg = cv2.resize(crop, (C.SEG_SIZE, C.SEG_SIZE), interpolation=cv2.INTER_AREA)
    gray = cv2.cvtColor(seg, cv2.COLOR_BGR2GRAY)
    r0 = eye.r * s * k
    # highlights are only inpainted inside the rough iris disc: an over-exposed sclera
    # is also "white and unsaturated" and must keep its edge against the iris
    glare_seg = glare_mask(seg)
    disc = np.zeros_like(glare_seg)
    cv2.circle(disc, (C.SEG_SIZE // 2, C.SEG_SIZE // 2), int(0.9 * r0 * (0.8 if wide else 1.0)), 255, -1)
    glare_seg = cv2.bitwise_and(glare_seg, disc)
    gray_f = cv2.inpaint(gray, glare_seg, 3, cv2.INPAINT_TELEA)
    gray_f = cv2.GaussianBlur(gray_f, (5, 5), 1.2).astype(np.float32)

    c0 = Circle(C.SEG_SIZE / 2, C.SEG_SIZE / 2, r0)
    # limbus: lateral sectors only (eyelids cover 12 and 6 o'clock)
    iris, iris_strength = daugman(gray_f, c0, (0.2 if wide else C.CENTER_SEARCH) * r0,
                                  ((C.LIMBUS_SEARCH_WIDE if wide else C.LIMBUS_SEARCH)[0] * r0,
                                   (C.LIMBUS_SEARCH_WIDE if wide else C.LIMBUS_SEARCH)[1] * r0),
                                  sectors=[(45, 135), (225, 315)])
    # pupil: full circle, centre may be slightly off the limbus centre
    pupil, pupil_strength = daugman(gray_f, Circle(iris.cx, iris.cy, 0), 0.08 * iris.r,
                                    (C.PUPIL_RATIO_RANGE[0] * iris.r, C.PUPIL_RATIO_RANGE[1] * iris.r),
                                    sectors=[(0, 360)])

    iris_c, pupil_c = iris.scaled(1 / k), pupil.scaled(1 / k)
    ring = ring_mask(crop.shape, pupil_c, iris_c)
    glare = glare_mask(crop)
    valid = cv2.bitwise_and(ring, cv2.bitwise_not(glare))
    eyelid_known = eye.eyelid_polygon is not None
    if eyelid_known:
        poly = cv2.transform(eye.eyelid_polygon.reshape(-1, 1, 2).astype(np.float64), M).reshape(-1, 2)
        lid = np.zeros(crop.shape[:2], np.uint8)
        cv2.fillPoly(lid, [np.round(poly).astype(np.int32)], 255)
        valid = cv2.bitwise_and(valid, lid)

    ring_px = max(1, int(np.count_nonzero(ring)))
    glare_frac = float(np.count_nonzero(cv2.bitwise_and(ring, glare))) / ring_px
    occl = 1.0 - float(np.count_nonzero(valid)) / ring_px
    q = {
        "sharpness": round(sharpness(gray), 1),
        "glare_fraction": round(glare_frac, 3),
        "occlusion": round(occl, 3),          # refined later by the strip eyelid detector
        "limbus_edge": round(iris_strength, 2),
        "pupil_edge": round(pupil_strength, 2),
        "eyelid_source": "landmarks" if eyelid_known else "strip_heuristic",
    }
    return Segmentation(eye.side, crop, s, pupil_c, iris_c, valid,
                        iris_diameter_src=2 * iris_c.r / s, quality=q)


def level_for(diameter_px: float) -> str | None:
    for th, lvl in C.LEVEL_THRESHOLDS:
        if diameter_px >= th:
            return lvl
    return None


def quality_gate(seg: Segmentation) -> list[str]:
    """Returns a list of hints (empty = frame accepted). Same strings the app shows."""
    q, hints = seg.quality, []
    if seg.iris_diameter_src < C.MIN_IRIS_DIAMETER_PX:
        hints.append("closer")              # «ближче»
    if q["sharpness"] < C.MIN_SHARPNESS:
        hints.append("hold_still")          # «тримайте нерухомо / фокус»
    if q["glare_fraction"] > C.MAX_GLARE_FRACTION:
        hints.append("less_light")          # «менше прямого світла»
    if q["occlusion"] > C.MAX_OCCLUSION:
        hints.append("open_eye_wider")      # «ширше відкрийте око»
    if q["limbus_edge"] < 1.0:
        hints.append("iris_not_found")
    return hints
