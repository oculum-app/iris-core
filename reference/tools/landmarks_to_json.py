"""Runs MediaPipe Face Landmarker on the desktop and writes eye landmarks for iris_cli --landmarks.
On the phone the same model runs natively (MediaPipeTasksVision / tasks-vision) and the app
passes the same points into iris_session_add_frame().

    python tools/landmarks_to_json.py face1.jpg face2.jpg -o landmarks.json
"""
import argparse
import json
import os
import sys

import cv2

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from iris_pipeline import config as C  # noqa: E402
from iris_pipeline.localize import face_landmarks  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("images", nargs="+")
    ap.add_argument("-o", "--out", default="landmarks.json")
    a = ap.parse_args()
    out = {}
    for path in a.images:
        img = cv2.imread(path)
        eyes = face_landmarks(img)
        if not eyes:
            print(f"{path}: no face found", file=sys.stderr)
            continue
        entry = {}
        for side, e in eyes.items():
            # iris: centre + 4 contour points (468..472 / 473..477), eyelid: 16 contour points
            entry[side] = {"iris": e.extra.get("iris_points"), "eyelid": e.eyelid_polygon.round(2).tolist()}
        out[os.path.basename(path)] = entry
        print(f"{path}: ok", file=sys.stderr)
    json.dump(out, open(a.out, "w"), indent=1)
    print("wrote", a.out)


if __name__ == "__main__":
    main()
