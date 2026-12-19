"""Step 6: deterministic features measured on the unwrapped strip.

Every function takes (strip_bgr, valid) and returns plain JSON-able data.
No randomness: k-means starts from L* quantiles, so the same strip always gives
the same passport (and the phone ports can be checked against golden files).
"""
from __future__ import annotations

import math

import cv2
import numpy as np

from . import config as C

COLOR_NAMES_UK = {
    "blue": "блакитний", "gray_blue": "сіро-блакитний", "gray": "сірий", "green": "зелений",
    "hazel": "горіховий", "amber": "бурштиновий", "light_brown": "світло-карий",
    "brown": "карий", "dark_brown": "темно-карий",
}
SPOT_NAMES_UK = {"orange": "помаранчева", "brown": "коричнева", "dark": "темна"}
RAYID_NAMES_UK = {"flower": "Квітка", "jewel": "Самоцвіт", "stream": "Потік", "shaker": "Трясун"}


# ------------------------------------------------------------------ utilities
def to_lab(bgr: np.ndarray) -> np.ndarray:
    """CIE L*a*b* with L in 0..100, a/b centred on 0 (OpenCV 8-bit convention undone)."""
    lab = cv2.cvtColor(bgr, cv2.COLOR_BGR2Lab).astype(np.float32)
    lab[..., 0] *= 100.0 / 255.0
    lab[..., 1:] -= 128.0
    return lab


def masked_blur(img: np.ndarray, valid: np.ndarray, ksize: tuple[int, int]) -> np.ndarray:
    """Normalised convolution: local mean that ignores invalid pixels."""
    m = (valid > 0).astype(np.float32)
    if img.ndim == 3:
        num = cv2.blur(img * m[..., None], ksize)
        den = cv2.blur(m, ksize)[..., None]
    else:
        num = cv2.blur(img * m, ksize)
        den = cv2.blur(m, ksize)
    return num / np.maximum(den, 1e-3)


def col_to_clock(x: float, W: int) -> float:
    deg = (x + 0.5) / W * 360.0
    clock = deg / 30.0
    clock = round(clock * 2) / 2              # half-hour resolution
    return 12.0 if clock == 0 else float(clock)


def row_to_zone(y: float, H: int) -> int:
    return int(min(C.N_ZONES, 1 + math.floor((y + 0.5) / H * C.N_ZONES)))


def name_color(L: float, a: float, b: float) -> str:
    chroma = math.hypot(a, b)
    if chroma < 6:
        return "gray" if L >= 40 else "dark_brown"
    if b < 0:
        return "blue" if chroma >= 10 else "gray_blue"
    if a < 0:
        return "green" if L >= 35 else "hazel"
    if a < 4:
        return "hazel"
    if chroma > 35 and L >= 45:
        return "amber"
    if L >= 45:
        return "light_brown"
    if L >= 28:
        return "brown"
    return "dark_brown"


def _components(binary: np.ndarray):
    n, lab, stats, cents = cv2.connectedComponentsWithStats(binary.astype(np.uint8), connectivity=8)
    for i in range(1, n):
        x, y, w, h, area = stats[i]
        yield i, lab, int(x), int(y), int(w), int(h), int(area), cents[i]


# ------------------------------------------------------------------ colour
def kmeans_lab(px: np.ndarray, k: int, iters: int):
    """Deterministic Lloyd k-means (initialised on L* quantiles), float64 like the C++ port."""
    px = px.astype(np.float64)
    order = np.argsort(px[:, 0], kind="stable")       # stable: same init as the C++ port
    centers = np.stack([px[order[int((i + 0.5) / k * (len(px) - 1))]] for i in range(k)])
    for _ in range(iters):
        d = ((px[:, None, :] - centers[None, :, :]) ** 2).sum(axis=2)
        lbl = d.argmin(axis=1)
        for i in range(k):
            sel = px[lbl == i]
            if len(sel):
                centers[i] = sel.mean(axis=0)
    return centers, np.bincount(lbl, minlength=k) / len(px)


def color_features(lab: np.ndarray, valid: np.ndarray, collarette_rho: float) -> dict:
    H, W = valid.shape
    rows = np.arange(H)[:, None].repeat(W, axis=1)
    rho = (rows + 0.5) / H
    v = valid > 0
    ciliary = v & (rho > max(collarette_rho + 0.05, 0.35)) & (rho < 0.9)
    pupillary = v & (rho > 0.05) & (rho < max(collarette_rho - 0.02, 0.1))
    base = np.median(lab[ciliary], axis=0) if ciliary.sum() > 50 else np.median(lab[v], axis=0)
    key = name_color(*base)
    sample = lab[v][:: max(1, int(v.sum() // 20000))]
    centers, shares = kmeans_lab(sample, C.KMEANS_K, C.KMEANS_ITERS)
    palette = sorted(
        [{"key": name_color(*c), "lab": [round(float(x), 1) for x in c], "share": round(float(s), 3)}
         for c, s in zip(centers, shares)], key=lambda d: -d["share"])
    het = {"present": False}
    if pupillary.sum() > 50 and ciliary.sum() > 50:
        inner = np.median(lab[pupillary], axis=0)
        outer = np.median(lab[ciliary], axis=0)
        de = float(np.linalg.norm(inner - outer))
        het = {"present": de >= C.HETEROCHROMIA_DE, "delta_e": round(de, 1)}
        if het["present"]:
            ik = name_color(*inner)
            het.update({"color": ik, "color_uk": COLOR_NAMES_UK[ik]})
    return {
        "base_color": {"key": key, "label_uk": COLOR_NAMES_UK[key], "lab": [round(float(x), 1) for x in base]},
        "palette": palette,
        "central_heterochromia": het,
    }


# ------------------------------------------------------------------ collarette
def collarette(L: np.ndarray, valid: np.ndarray) -> dict:
    H, W = L.shape
    nb = C.COLLARETTE_BINS
    lo, hi = int(C.COLLARETTE_RANGE[0] * H), int(C.COLLARETTE_RANGE[1] * H)
    Ls = cv2.GaussianBlur(L, (0, 0), sigmaX=W / 360.0 * 2, sigmaY=H / 64.0)
    gy = np.abs(np.diff(Ls, axis=0))                         # (H-1, W)
    pos, strength = np.full(nb, np.nan), np.zeros(nb)
    for b in range(nb):
        c0, c1 = b * W // nb, (b + 1) * W // nb
        vb = valid[lo:hi, c0:c1] > 0
        if vb.mean() < 0.6:
            continue
        prof = gy[lo:hi, c0:c1].mean(axis=1)
        i = int(np.argmax(prof))
        pos[b] = (lo + i + 1) / H
        strength[b] = prof[i]
    ok = ~np.isnan(pos)
    if ok.sum() < nb // 4:
        return {"detected": False}
    med = float(np.nanmedian(pos))
    spread = float(np.nanstd(pos))
    s_med = float(np.median(strength[ok]))
    breaks = [b for b in range(nb) if ok[b] and (strength[b] < 0.35 * s_med or abs(pos[b] - med) > 0.12)]
    # merge neighbouring break bins into clock positions
    clocks, run = [], []
    for b in breaks + [None]:
        if b is not None and (not run or b == run[-1] + 1):
            run.append(b)
            continue
        if run:
            centre = (run[0] + run[-1] + 1) / 2 * (W / nb)
            clocks.append(col_to_clock(centre - 0.5, W))
        run = [b] if b is not None else []
    return {
        "detected": True,
        "rho": round(med, 3),                    # position between pupil (0) and limbus (1)
        "irregularity": round(spread, 3),
        "shape": "even" if spread < 0.04 else "irregular",
        "shape_uk": "рівний" if spread < 0.04 else "нерівний",
        "breaks_at_clock": sorted(set(clocks)),
        "coverage": round(float(ok.mean()), 2),
    }


# ------------------------------------------------------------------ texture objects
def _highpass(L, valid, H, W):
    bg = masked_blur(L, valid, (max(3, W // 32) | 1, max(3, H // 4) | 1))
    return L - bg


def lacunae(L: np.ndarray, valid: np.ndarray) -> list[dict]:
    H, W = L.shape
    # background mostly along the arc: colour changes radially (heterochromia, collarette)
    bg = masked_blur(L, valid, (max(3, W // 12) | 1, max(3, H // 16) | 1))
    # adaptive: a strongly fibred iris needs a deeper hole to count as a lacuna
    tex = float(np.std((L - bg)[valid > 0])) if np.any(valid) else 0.0
    delta = max(C.LACUNA_DARK_DELTA, 2.2 * tex)
    dark = ((bg - L) > delta) & (valid > 0)
    dark[: int(0.06 * H)] = False
    dark[int(0.94 * H):] = False
    dark = cv2.morphologyEx(dark.astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    dark = cv2.morphologyEx(dark, cv2.MORPH_CLOSE, np.ones((3, 3), np.uint8))
    out, total = [], W * H
    for i, lab, x, y, w, h, area, (cx, cy) in _components(dark):
        frac = area / total
        if frac < C.LACUNA_MIN_AREA or frac > 0.08:
            continue
        if h > 3 * w:                            # thin radial line: fibre gap / radius solaris
            continue
        if w > 4 * h:                            # long arc -> nerve ring
            continue
        if area / (w * h) < 0.35:                # not a closed, compact shape
            continue
        contrast = float((bg - L)[lab == i].mean())
        size = "small" if frac < 0.002 else ("medium" if frac < 0.006 else "large")
        out.append({
            "clock": col_to_clock(cx, W), "zone": row_to_zone(cy, H),
            "size": size, "size_uk": {"small": "мала", "medium": "середня", "large": "велика"}[size],
            "area_fraction": round(frac, 4),
            "confidence": round(min(1.0, contrast / (2.5 * delta)), 2),
        })
    return sorted(out, key=lambda d: (d["clock"], d["zone"]))


def pigment_spots(lab: np.ndarray, valid: np.ndarray) -> list[dict]:
    H, W = valid.shape
    bg = masked_blur(lab, valid, (max(3, W // 24) | 1, max(3, H // 16) | 1))
    de = np.linalg.norm(lab - bg, axis=2)
    db = lab[..., 2] - bg[..., 2]
    chroma, chroma_bg = np.hypot(lab[..., 1], lab[..., 2]), np.hypot(bg[..., 1], bg[..., 2])
    # pigment = more saturated and warmer than the surrounding stroma, not just darker
    spot = ((de > C.PIGMENT_DE) & (db > C.PIGMENT_DB) & (lab[..., 2] > 8)
            & (chroma - chroma_bg > C.PIGMENT_DB) & (valid > 0))
    spot = cv2.morphologyEx(spot.astype(np.uint8), cv2.MORPH_OPEN, np.ones((2, 2), np.uint8))
    out, total = [], W * H
    for i, lbl, x, y, w, h, area, (cx, cy) in _components(spot):
        frac = area / total
        if not (C.PIGMENT_MIN_AREA <= frac <= C.PIGMENT_MAX_AREA):
            continue
        if max(w, h) > 3.5 * min(w, h):
            continue
        Lm, am, bm = (float(v) for v in lab[lbl == i].mean(axis=0))
        kind = "dark" if Lm < 25 else ("orange" if bm > 25 and am > 8 else "brown")
        out.append({"clock": col_to_clock(cx, W), "zone": row_to_zone(cy, H),
                    "color": kind, "color_uk": SPOT_NAMES_UK[kind],
                    "area_fraction": round(frac, 4)})
    return sorted(out, key=lambda d: (d["clock"], d["zone"]))


def nerve_rings(L: np.ndarray, valid: np.ndarray, collarette_rho: float | None) -> dict:
    """Concentric contraction furrows: long dark arcs at constant rho."""
    H, W = L.shape
    hp = _highpass(L, valid, H, W)
    hp = cv2.blur(hp, (max(3, W // 36) | 1, 1))                  # smooth along the arc
    arcs = (hp < -2.5) & (valid > 0)
    arcs[: int(0.3 * H)] = False
    arcs[int(0.9 * H):] = False                         # limbus band is reported separately
    min_w = C.RING_MIN_EXTENT_DEG / 360.0 * W
    found = []
    for i, lab, x, y, w, h, area, (cx, cy) in _components(arcs):
        if w >= min_w and h <= 0.15 * H:
            rho = (cy + 0.5) / H
            if collarette_rho is not None and abs(rho - collarette_rho) < 0.05:
                continue
            found.append((rho, w / W * 360.0))
    found.sort()
    rings = []
    for rho, ext in found:                                  # merge arcs at the same radius
        if rings and abs(rings[-1]["rho"] - rho) < 0.06:
            rings[-1]["extent_deg"] = round(min(360.0, rings[-1]["extent_deg"] + ext), 0)
        else:
            rings.append({"rho": round(float(rho), 3), "extent_deg": float(round(ext, 0))})
    return {"count": len(rings), "rings": rings}


def radii_solaris(L: np.ndarray, valid: np.ndarray) -> dict:
    """Long thin dark radial lines (spokes) running from the pupil side outwards."""
    H, W = L.shape
    hp = _highpass(L, valid, H, W)
    hp = cv2.blur(hp, (1, max(3, H // 8) | 1))                   # smooth along the radius
    # threshold relative to the fibre texture itself, so ordinary fibres do not count
    thr = max(4.0, 2.5 * float(np.std(hp[valid > 0]))) if np.any(valid) else 4.0
    lines = (hp < -thr) & (valid > 0)
    found = []
    for i, lab, x, y, w, h, area, (cx, cy) in _components(lines):
        if h >= C.RADIUS_MIN_HEIGHT * H and w <= 0.02 * W and h >= 4 * w:
            found.append(col_to_clock(cx, W))
    return {"count": len(found), "at_clock": sorted(found)}


def radial_coherence(L: np.ndarray, valid: np.ndarray) -> float:
    """+1 = texture made only of radial fibres (Stream), 0 = isotropic, <0 = concentric.
    A short background along the arc removes every concentric structure first."""
    H, W = L.shape
    hp = L - masked_blur(L, valid, (max(3, W // 64) | 1, 1))
    hp = cv2.GaussianBlur(hp, (0, 0), 1.0)
    gx = cv2.Sobel(hp, cv2.CV_32F, 1, 0, ksize=3)
    gy = cv2.Sobel(hp, cv2.CV_32F, 0, 1, ksize=3)
    m = cv2.erode(valid, np.ones((7, 7), np.uint8)) > 0
    if not m.any():
        return 0.0
    ex, ey = float((gx[m] ** 2).sum()), float((gy[m] ** 2).sum())
    return (ex - ey) / max(ex + ey, 1e-6)


def limbus_ring(L: np.ndarray, valid: np.ndarray) -> dict:
    H, _ = L.shape
    v = valid > 0
    outer = L[int(0.9 * H):][v[int(0.9 * H):]]
    mid = L[int(0.6 * H):int(0.85 * H)][v[int(0.6 * H):int(0.85 * H)]]
    if len(outer) < 50 or len(mid) < 50:
        return {"present": False}
    d = float(np.median(mid) - np.median(outer))
    return {"present": d > 6.0, "darkening_L": round(d, 1)}


def rayid_type(n_lac: int, lac_area: float, n_pig: int, coherence: float) -> dict:
    f = 0.6 * min(1.0, n_lac / 4) + 0.4 * min(1.0, lac_area / 0.03)
    j = min(1.0, n_pig / 4)
    s = max(0.0, min(1.0, (coherence - 0.3) / 0.5)) * (1 - max(f, j))
    sh = min(f, j) + 0.2 if (f >= 0.5 and j >= 0.5) else 0.0
    scores = {"flower": f, "jewel": j, "stream": s, "shaker": sh}
    if max(scores.values()) < 0.15:
        scores["stream"] = 0.15                 # smooth iris with no marks is closest to Stream
    best = max(scores, key=scores.get)
    total = sum(scores.values())
    return {"value": best, "label_uk": RAYID_NAMES_UK[best],
            "confidence": round(scores[best] / total, 2) if total else 0.0,
            "scores": {k: round(v, 2) for k, v in scores.items()}}


# ------------------------------------------------------------------ all together
def extract(strip_bgr: np.ndarray, valid: np.ndarray, level: str) -> dict:
    lab = to_lab(strip_bgr)
    L = lab[..., 0]
    col = collarette(L, valid)
    c_rho = col.get("rho") if col.get("detected") else None
    feats = color_features(lab, valid, c_rho if c_rho else 0.33)
    if level == "color_only":
        feats["level_note"] = "iris too small in frame: only colour is measured"
        return feats
    lac = lacunae(L, valid)
    pig = pigment_spots(lab, valid)
    coh = radial_coherence(L, valid)
    feats.update({
        "collarette": col,
        "lacunae": lac,
        "pigment_spots": pig,
        "nerve_rings": nerve_rings(L, valid, c_rho),
        "radii_solaris": radii_solaris(L, valid),
        "limbus_ring": limbus_ring(L, valid),
        "radial_fiber_coherence": round(coh, 3),
    })
    feats["rayid_type"] = rayid_type(len(lac), sum(d["area_fraction"] for d in lac), len(pig), coh)
    return feats
