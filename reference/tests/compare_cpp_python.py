"""Parity test: the C++ core (iris_cli) must produce the same passport as the Python prototype.

    python tests/compare_cpp_python.py --cli cpp/build/iris_cli

Compares every field that the LLM reads: counts and positions exactly, numbers within
small tolerances (C++ and numpy round floats slightly differently).
"""
import argparse
import glob
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)
sys.path.insert(0, os.path.join(ROOT, "tools"))

from iris_pipeline import analyze  # noqa: E402
from synthetic_eye import VARIANTS, make_variant  # noqa: E402

SAMPLES = os.path.join(ROOT, "samples", "synthetic")
TOL = {"lab": 1.0, "delta_e": 1.5, "rho": 0.02, "irregularity": 0.02, "area_fraction": 0.0006,
       "confidence": 0.08, "share": 0.1, "radial_fiber_coherence": 0.05, "darkening_L": 1.0,
       "pupil_iris_ratio": 0.01, "iris_diameter_px": 3.0, "sharpness": 15.0, "occlusion": 0.02,
       "score": 0.03, "gains_bgr": 0.02, "sclera_px": 40, "extent_deg": 6.0, "scores": 0.08,
       "capture_quality": 0.03, "coverage": 0.06}


def diff(a, b, path="", out=None):
    out = [] if out is None else out
    key = path.split(".")[-1].split("[")[0]
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a or k not in b:
                out.append(f"{path}.{k}: only in {'python' if k in a else 'cpp'}")
            else:
                diff(a[k], b[k], f"{path}.{k}", out)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            out.append(f"{path}: len {len(a)} != {len(b)}")
        for i, (x, y) in enumerate(zip(a, b)):
            diff(x, y, f"{path}[{i}]", out)
    elif isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool):
        tol = TOL.get(key, TOL.get(path.split(".")[-2] if "." in path else "", 0.0))
        if abs(a - b) > tol + 1e-9:
            out.append(f"{path}: {a} != {b}")
    elif a != b:
        out.append(f"{path}: {a!r} != {b!r}")
    return out


def frames(name, r):
    p = sorted(glob.glob(os.path.join(SAMPLES, f"{name}_r{r}_*.jpg")))
    if not p:
        os.makedirs(SAMPLES, exist_ok=True)
        p = make_variant(SAMPLES, name, frames=5 if r >= 200 else 3, iris_r=r)
    return p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default=os.path.join(os.path.dirname(ROOT), "core", "build", "iris_cli"))
    a = ap.parse_args()
    total_bad = 0
    for name in VARIANTS:
        for r in (330, 260, 160):
            fr = frames(name, r)
            py, _ = analyze(right=fr)
            out = subprocess.run([a.cli, "--right", *fr], capture_output=True, text=True, check=True).stdout
            cpp = json.loads(out)
            d = diff(py, cpp)
            total_bad += bool(d)
            print(f"{name:13s} r={r}: {'OK' if not d else str(len(d)) + ' differences'}")
            for x in d[:12]:
                print("     ", x)
    print("\nRESULT:", "all passports match" if not total_bad else f"{total_bad} cases differ")
    sys.exit(1 if total_bad else 0)


if __name__ == "__main__":
    main()
