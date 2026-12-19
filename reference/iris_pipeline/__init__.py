"""Iris-analysis prototype: photo(s) of an eye -> deterministic "iris passport" JSON.
Mirrors the on-device pipeline planned for iOS and Android (see README.md)."""
from .config import PIPELINE_VERSION, SCHEMA
from .pipeline import analyze, analyze_eye, build_passport, to_json

__all__ = ["analyze", "analyze_eye", "build_passport", "to_json", "PIPELINE_VERSION", "SCHEMA"]
