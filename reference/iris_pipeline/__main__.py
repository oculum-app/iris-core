"""CLI:  python -m iris_pipeline --right r1.jpg r2.jpg --left l1.jpg -o passport.json
       python -m iris_pipeline --face selfie.jpg --mirrored"""
import argparse
import sys

from .pipeline import analyze, to_json


def main(argv=None):
    p = argparse.ArgumentParser(prog="iris_pipeline")
    p.add_argument("--left", nargs="*", default=[], help="close-up frames of the LEFT eye")
    p.add_argument("--right", nargs="*", default=[], help="close-up frames of the RIGHT eye")
    p.add_argument("--face", nargs="*", default=[], help="frames with the whole face (both eyes)")
    p.add_argument("--mirrored", action="store_true", help="front-camera (selfie) frames")
    p.add_argument("--debug-dir", help="write strip / overlay PNGs here")
    p.add_argument("-o", "--out", help="output JSON path (default: stdout)")
    a = p.parse_args(argv)
    if not (a.left or a.right or a.face):
        p.error("give at least one of --left / --right / --face")
    passport, results = analyze(a.left, a.right, a.face, a.mirrored, keep_debug=bool(a.debug_dir))
    if a.debug_dir:
        from .debug import save_debug
        save_debug(results, a.debug_dir)
    js = to_json(passport)
    if a.out:
        open(a.out, "w", encoding="utf-8").write(js)
    else:
        sys.stdout.write(js + "\n")


if __name__ == "__main__":
    main()
