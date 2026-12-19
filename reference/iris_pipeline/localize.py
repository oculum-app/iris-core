"""Step 3 of the pipeline: find the eye and a rough iris circle.

Two paths, exactly like on the phone:
* face_landmarks(): MediaPipe Face Landmarker (iOS: MediaPipeTasksVision pod,
  Android: com.google.mediapipe:tasks-vision). Used while the face is in view.
* closeup_circle(): for macro close-ups (10-15 cm, only the eye in frame) the face
  detector usually fails, so a Hough circle on a downscaled grey image is used.
  The app already knows which eye it asked the user to shoot.
"""
from __future__ import annotations

import os
import urllib.request
from dataclasses import dataclass, field

import cv2
import numpy as np

from . import config as C
from .circles import Circle, daugman


@dataclass
class EyeLocation:
    side: str                      # "left" | "right" (subject's eye)
    cx: float                      # iris centre, px in the full frame
    cy: float
    r: float                       # iris radius, px
    eyelid_polygon: np.ndarray | None = None   # Nx2 float32, full-frame px
    source: str = "mediapipe"
    extra: dict = field(default_factory=dict)


_landmarker = None


def _get_landmarker(model_path: str | None = None):
    global _landmarker
    if _landmarker is not None:
        return _landmarker
    from mediapipe.tasks.python import BaseOptions
    from mediapipe.tasks.python import vision

    model_path = model_path or os.path.join(os.path.dirname(__file__), "..", "models", "face_landmarker.task")
    model_path = os.path.abspath(model_path)
    if not os.path.exists(model_path):
        os.makedirs(os.path.dirname(model_path), exist_ok=True)
        urllib.request.urlretrieve(C.FACE_LANDMARKER_URL, model_path)
    opts = vision.FaceLandmarkerOptions(
        base_options=BaseOptions(model_asset_path=model_path),
        running_mode=vision.RunningMode.IMAGE,
        num_faces=1,
    )
    _landmarker = vision.FaceLandmarker.create_from_options(opts)
    return _landmarker


def face_landmarks(image_bgr: np.ndarray, model_path: str | None = None) -> dict[str, EyeLocation]:
    """Returns {"left": EyeLocation, "right": EyeLocation} or {} if no face."""
    import mediapipe as mp

    h, w = image_bgr.shape[:2]
    rgb = cv2.cvtColor(image_bgr, cv2.COLOR_BGR2RGB)
    res = _get_landmarker(model_path).detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb))
    if not res.face_landmarks:
        return {}
    lm = res.face_landmarks[0]
    pts = np.array([[p.x * w, p.y * h] for p in lm], dtype=np.float32)
    out = {}
    for side in ("left", "right"):
        idx = C.IRIS_LANDMARKS[side]
        c = pts[idx[0]]
        r = float(np.mean(np.linalg.norm(pts[idx[1:]] - c, axis=1)))
        out[side] = EyeLocation(side, float(c[0]), float(c[1]), r,
                                eyelid_polygon=pts[C.EYELID_LANDMARKS[side]].copy(), source="mediapipe",
                                extra={"iris_points": pts[idx].round(2).tolist()})
    return out


def _pupil_seed(g: np.ndarray):
    """Darkest compact round blob = pupil. Tries a few thresholds above the darkest
    level and keeps the roundest sizeable blob. Returns (x, y, r) in g pixels or None."""
    base = float(np.percentile(g, 0.1))
    best, best_score = None, 0.0
    for dt in (12, 25, 40):
        m = (g <= base + dt).astype(np.uint8)
        m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (7, 7)))
        m = cv2.morphologyEx(m, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (3, 3)))
        cnts, _ = cv2.findContours(m, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        for c in cnts:
            area = cv2.contourArea(c)
            if area < 30 or area > 0.25 * g.size:
                continue
            per = cv2.arcLength(c, True)
            circ = 4 * np.pi * area / max(per * per, 1e-6)
            (x, y), r = cv2.minEnclosingCircle(c)
            fill = area / (np.pi * r * r + 1e-6)
            if circ < 0.6 or fill < 0.6:
                continue
            score = np.sqrt(area) * circ * fill
            if score > best_score:
                best, best_score = (x, y, float(np.sqrt(area / np.pi))), score
    return best


def closeup_circle(image_bgr: np.ndarray, side: str) -> EyeLocation | None:
    """Rough iris circle for an eye close-up (no face visible):
    pupil = darkest round blob, then the limbus = strongest dark->bright edge on the
    lateral sectors around it (integro-differential operator). Hough is the fallback."""
    h, w = image_bgr.shape[:2]
    scale = 480.0 / max(h, w)
    small = cv2.resize(image_bgr, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA)
    g = cv2.medianBlur(cv2.cvtColor(small, cv2.COLOR_BGR2GRAY), 5)
    gf = cv2.GaussianBlur(g, (5, 5), 1.5).astype(np.float32)
    seed = _pupil_seed(g)
    if seed is not None and seed[2] >= 3:
        x, y, rp = seed
        r_hi = min(5.0 * rp, 0.48 * min(g.shape))
        c, strength = daugman(gf, Circle(float(x), float(y), 3 * rp), 0.12 * 3 * rp,
                              (1.6 * rp, r_hi), sectors=[(55, 125), (235, 305)])
        if strength > 2.0:
            return EyeLocation(side, c.cx / scale, c.cy / scale, c.r / scale, None, source="pupil_seed",
                               extra={"pupil_r": rp / scale})
    min_r, max_r = int(min(g.shape) * 0.10), int(min(g.shape) * 0.48)
    circles = cv2.HoughCircles(g, cv2.HOUGH_GRADIENT, dp=1.5, minDist=min(g.shape),
                               param1=80, param2=25, minRadius=min_r, maxRadius=max_r)
    if circles is None:
        return None
    x, y, r = circles[0][0]
    c, _ = daugman(gf, Circle(float(x), float(y), float(r)), 0.25 * r,
                   (0.7 * r, min(1.4 * r, 0.48 * min(g.shape))), sectors=[(55, 125), (235, 305)])
    return EyeLocation(side, c.cx / scale, c.cy / scale, c.r / scale, None, source="hough")


def locate(image_bgr: np.ndarray, side: str | None = None, model_path: str | None = None) -> list[EyeLocation]:
    """Cascade: try the face landmarker first, fall back to the close-up path."""
    eyes = {}
    try:
        eyes = face_landmarks(image_bgr, model_path)
    except Exception as exc:  # mediapipe missing / model download failed
        eyes = {}
        print(f"[localize] face landmarker unavailable: {exc}")
    if eyes:
        if side:
            return [eyes[side]]
        return [eyes["right"], eyes["left"]]
    loc = closeup_circle(image_bgr, side or "right")
    return [loc] if loc else []
