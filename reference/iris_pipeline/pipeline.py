"""End-to-end: frames of one or both eyes -> "iris passport" JSON.

    frames ──> locate (MediaPipe | Hough) ──> crop ──> quality gate ──> segment (Daugman)
           ──> sclera white balance ──> rubber-sheet strip ──> fuse N frames (median)
           ──> features ──> passport JSON (the only thing that leaves the phone)
"""
from __future__ import annotations

import json
import time
from dataclasses import dataclass, field

import cv2
import numpy as np

from . import config as C
from . import features as F
from .localize import locate
from .normalize import fuse, sclera_white_balance, strip_eyelid_mask, unwrap
from .segment import level_for, quality_gate, segment


@dataclass
class EyeResult:
    side: str
    passport: dict | None
    accepted: int
    rejected: list = field(default_factory=list)
    debug: dict = field(default_factory=dict)


def load(path_or_array, mirrored: bool = False) -> np.ndarray:
    img = cv2.imread(path_or_array, cv2.IMREAD_COLOR) if isinstance(path_or_array, str) else path_or_array
    if img is None:
        raise FileNotFoundError(path_or_array)
    return cv2.flip(img, 1) if mirrored else img


def analyze_eye(frames: list[np.ndarray], side: str | None = None, keep_debug: bool = False) -> list[EyeResult]:
    """Analyse 1..N frames. If `side` is None and a face is visible, both eyes are analysed."""
    t0 = time.perf_counter()
    per_side: dict[str, dict] = {}
    for fi, img in enumerate(frames):
        for eye in locate(img, side):
            bucket = per_side.setdefault(eye.side, {"strips": [], "valids": [], "segs": [], "rej": [],
                                                    "wb": None, "level": None})
            seg = segment(img, eye)
            hints = quality_gate(seg)
            lvl = level_for(seg.iris_diameter_src)
            if hints or lvl is None:
                bucket["rej"].append({"frame": fi, "hints": hints or ["closer"], "quality": seg.quality,
                                      "iris_diameter_px": round(seg.iris_diameter_src, 1)})
                continue
            # the level is fixed by the first accepted frame so all strips have the same size
            bucket["level"] = bucket["level"] or lvl
            balanced, wb = sclera_white_balance(seg)
            bucket["wb"] = bucket["wb"] or wb
            strip, valid = unwrap(seg, balanced, C.NORM_SIZE[bucket["level"]])
            if seg.quality["eyelid_source"] != "landmarks":
                valid = strip_eyelid_mask(strip, valid)
            bucket["strips"].append(strip)
            bucket["valids"].append(valid)
            bucket["segs"].append(seg)

    results = []
    for s, b in per_side.items():
        if not b["strips"]:
            results.append(EyeResult(s, None, 0, b["rej"]))
            continue
        strip, valid = fuse(b["strips"], b["valids"])
        feats = F.extract(strip, valid, b["level"])
        segs = b["segs"]
        ratio = float(np.median([g.pupil.r / g.iris.r for g in segs]))
        occl = 1.0 - float(np.count_nonzero(valid)) / valid.size
        q = {
            "frames_used": len(segs),
            "frames_rejected": len(b["rej"]),
            "iris_diameter_px": round(float(np.median([g.iris_diameter_src for g in segs])), 1),
            "sharpness": round(float(np.median([g.quality["sharpness"] for g in segs])), 1),
            "occlusion": round(occl, 3),
            "white_balance": b["wb"],
        }
        q["score"] = round(_quality_score(q), 2)
        eye_pp = {"level": b["level"], **feats, "pupil_iris_ratio": round(ratio, 3), "quality": q}
        dbg = {"strip": strip, "valid": valid, "seg": segs[0]} if keep_debug else {}
        results.append(EyeResult(s, eye_pp, len(segs), b["rej"], dbg))
    for r in results:
        r.debug["elapsed_ms"] = round((time.perf_counter() - t0) * 1000, 1)
    return results


def _quality_score(q: dict) -> float:
    sharp = min(1.0, q["sharpness"] / (3 * C.MIN_SHARPNESS))
    size = min(1.0, q["iris_diameter_px"] / 600)
    occl = 1.0 - min(1.0, q["occlusion"] / 0.5)
    frames = min(1.0, q["frames_used"] / 5)
    return 0.3 * sharp + 0.3 * size + 0.25 * occl + 0.15 * frames


def asymmetry(left: dict, right: dict) -> dict:
    out = {"color_delta_e": round(float(np.linalg.norm(np.array(left["base_color"]["lab"]) -
                                                         np.array(right["base_color"]["lab"]))), 1)}
    if "rayid_type" in left and "rayid_type" in right:
        out["rayid_type_differs"] = left["rayid_type"]["value"] != right["rayid_type"]["value"]
        out["lacunae_count_diff"] = len(left["lacunae"]) - len(right["lacunae"])
    out["pupil_ratio_diff"] = round(left["pupil_iris_ratio"] - right["pupil_iris_ratio"], 3)
    return out


def build_passport(results: list[EyeResult]) -> dict:
    pp = {"schema": C.SCHEMA, "pipeline_version": C.PIPELINE_VERSION,
          "clock_convention": "12 at top, clockwise as seen on the photo (viewer facing the person)",
          "zones": C.N_ZONES}
    rejected = {}
    for r in results:
        if r.passport:
            pp[r.side] = r.passport
        if r.rejected:
            rejected[r.side] = [x["hints"] for x in r.rejected]
    scores = [pp[s]["quality"]["score"] for s in ("left", "right") if s in pp]
    pp["capture_quality"] = round(float(np.mean(scores)), 2) if scores else 0.0
    if "left" in pp and "right" in pp:
        pp["asymmetry"] = asymmetry(pp["left"], pp["right"])
    if rejected:
        pp["rejected_frames_hints"] = rejected
    return pp


def analyze(left: list | None = None, right: list | None = None, face: list | None = None,
            mirrored: bool = False, keep_debug: bool = False):
    """High-level API.
    left / right: lists of close-up frames (paths or BGR arrays) of that eye.
    face: frames where the whole face is visible (both eyes analysed via MediaPipe).
    Returns (passport_dict, eye_results)."""
    results = []
    if face:
        results += analyze_eye([load(f, mirrored) for f in face], None, keep_debug)
    for side, frames in (("left", left), ("right", right)):
        if frames:
            results = [r for r in results if r.side != side]
            results += analyze_eye([load(f, mirrored) for f in frames], side, keep_debug)
    return build_passport(results), results


def to_json(passport: dict) -> str:
    return json.dumps(passport, ensure_ascii=False, indent=2)
