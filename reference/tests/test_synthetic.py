"""Golden tests on synthetic eyes with known features.

Run:  python -m pytest -q tests      (or: python tests/test_synthetic.py)
The iOS / Android ports run the same images and must produce passports within the
same tolerances (counts exact, clock +-0.5 h, zone +-1).
"""
import glob
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)
sys.path.insert(0, os.path.join(ROOT, "tools"))

from iris_pipeline import analyze  # noqa: E402
from synthetic_eye import VARIANTS, make_variant  # noqa: E402

SAMPLES = os.path.join(ROOT, "samples", "synthetic")


def _frames(name, r):
    paths = sorted(glob.glob(os.path.join(SAMPLES, f"{name}_r{r}_*.jpg")))
    if not paths:
        os.makedirs(SAMPLES, exist_ok=True)
        paths = make_variant(SAMPLES, name, frames=5 if r >= 200 else 3, iris_r=r)
    return paths


def _check(name, eye, truth, strict_positions=True):
    exp = truth["expect"]
    errs = []
    if "base_color" in exp and eye["base_color"]["key"] != exp["base_color"]:
        errs.append(f"base_color {eye['base_color']['key']} != {exp['base_color']}")
    if "heterochromia" in exp and eye["central_heterochromia"]["present"] != exp["heterochromia"]:
        errs.append("heterochromia")
    if "lacunae" in exp and len(eye["lacunae"]) != exp["lacunae"]:
        errs.append(f"lacunae {len(eye['lacunae'])} != {exp['lacunae']}")
    if "pigment_spots" in exp and len(eye["pigment_spots"]) != exp["pigment_spots"]:
        errs.append(f"pigment_spots {len(eye['pigment_spots'])} != {exp['pigment_spots']}")
    if "nerve_rings" in exp and eye["nerve_rings"]["count"] != exp["nerve_rings"]:
        errs.append(f"nerve_rings {eye['nerve_rings']['count']} != {exp['nerve_rings']}")
    if "radii_solaris" in exp and eye["radii_solaris"]["count"] != exp["radii_solaris"]:
        errs.append(f"radii_solaris {eye['radii_solaris']['count']} != {exp['radii_solaris']}")
    if "rayid_type" in exp and eye["rayid_type"]["value"] != exp["rayid_type"]:
        errs.append(f"rayid {eye['rayid_type']['value']} != {exp['rayid_type']}")
    if strict_positions:
        for lac in truth["lacunae"]:
            zone = min(7, 1 + int(lac["rho"] * 7))
            if not any(abs(((d["clock"] - lac["clock"] + 6) % 12) - 6) <= 0.5 and abs(d["zone"] - zone) <= 1
                       for d in eye["lacunae"]):
                errs.append(f"lacuna at {lac['clock']}h not found")
    return errs


def run_all(verbose=True):
    failures = {}
    for name, truth in VARIANTS.items():
        for r, level in ((330, "detailed"), (260, "basic"), (160, "basic")):
            pp, _ = analyze(right=_frames(name, r))
            eye = pp.get("right")
            if eye is None:
                failures[f"{name}@{r}"] = ["no passport", pp.get("rejected_frames_hints")]
                continue
            errs = _check(name, eye, truth, strict_positions=(r >= 200))
            if eye["level"] != level:
                errs.append(f"level {eye['level']} != {level}")
            if verbose:
                print(f"{name:13s} r={r:3d} level={eye['level']:10s} "
                      f"rayid={eye['rayid_type']['value'] if 'rayid_type' in eye else '-':7s} "
                      f"lac={len(eye.get('lacunae', []))} spots={len(eye.get('pigment_spots', []))} "
                      f"rings={eye.get('nerve_rings', {}).get('count', '-')} "
                      f"radii={eye.get('radii_solaris', {}).get('count', '-')} "
                      f"color={eye['base_color']['key']}  {'OK' if not errs else errs}")
            if errs:
                failures[f"{name}@{r}"] = errs
    # tiny iris -> colour only
    pp, _ = analyze(right=_frames("brown_stream", 75))
    lvl = pp.get("right", {}).get("level")
    if verbose:
        print(f"brown_stream  r= 75 level={lvl}")
    if lvl != "color_only":
        failures["brown_stream@75"] = [f"level {lvl}"]
    return failures


def test_synthetic_golden():
    failures = run_all(verbose=False)
    assert not failures, json.dumps(failures, indent=1)


if __name__ == "__main__":
    f = run_all()
    print("\nFAILURES:", json.dumps(f, indent=1) if f else "none")
    sys.exit(1 if f else 0)
