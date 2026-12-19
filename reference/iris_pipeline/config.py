"""Shared constants of the iris pipeline.

Every number here is part of the "contract" between this Python prototype and the
iOS / Android ports. When a port is written, copy this file 1:1 (Swift struct /
Kotlin object). Golden tests in tests/ compare passports produced with these values.
"""

PIPELINE_VERSION = "0.1.0"
SCHEMA = "iris-passport/1"

# --- MediaPipe Face Landmarker (same .task file is used on iOS and Android) ---
FACE_LANDMARKER_URL = (
    "https://storage.googleapis.com/mediapipe-models/face_landmarker/"
    "face_landmarker/float16/latest/face_landmarker.task"
)
# Iris landmarks of the 478-point mesh: centre + 4 contour points.
# 468..472 belong to the subject's RIGHT eye, 473..477 to the LEFT eye.
IRIS_LANDMARKS = {"right": [468, 469, 470, 471, 472], "left": [473, 474, 475, 476, 477]}
# Eyelid contour (closed polygon) for each eye.
EYELID_LANDMARKS = {
    "right": [33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7],
    "left": [263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249],
}

# --- Cascade / capture ---
PREVIEW_SIZE = (640, 480)        # cheap tracking resolution on the phone
CROP_SCALE = 1.5                 # crop side = CROP_SCALE * iris diameter
CROP_MAX_SIDE = 768              # crop is resized down to this if larger
QUALITY_SIZE = 256               # quality checks run on a 256x256 grey crop

# --- Quality gates ---
MIN_SHARPNESS = 40.0             # variance of Laplacian on the 256 crop
MAX_GLARE_FRACTION = 0.06        # of iris pixels
MAX_OCCLUSION = 0.25             # eyelids + glare, fraction of iris ring
MIN_IRIS_DIAMETER_PX = 120       # below this the frame is rejected

# Analysis level by iris diameter in the source frame (pixels)
LEVEL_THRESHOLDS = [            # (min diameter, level)
    (600, "detailed"),
    (300, "basic"),
    (MIN_IRIS_DIAMETER_PX, "color_only"),
]

# --- Segmentation (classic, Daugman integro-differential) ---
SEG_SIZE = 256                   # segmentation runs on a 256x256 crop
PUPIL_RATIO_RANGE = (0.15, 0.75) # pupil radius / iris radius search range
LIMBUS_SEARCH = (0.85, 1.15)     # iris radius search range around a MediaPipe estimate
LIMBUS_SEARCH_WIDE = (0.70, 1.45)  # ...around a rough Hough estimate (close-up path)
CENTER_SEARCH = 0.10             # +- fraction of radius for centre search
GLARE_V = 235                    # HSV value threshold for specular highlights
GLARE_S = 60                     # ...with saturation below this

# --- Rubber-sheet normalisation ---
NORM_SIZE = {"basic": (1024, 128), "detailed": (2048, 256), "color_only": (512, 64)}
# theta = 0 at 12 o'clock, growing clockwise as seen on the (non-mirrored) photo.

# --- Features ---
N_ZONES = 7                      # Jensen-style zones from pupil (1) to limbus (7)
KMEANS_K = 3
KMEANS_ITERS = 12
HETEROCHROMIA_DE = 12.0          # delta-E (CIE76) inner vs outer band
COLLARETTE_RANGE = (0.12, 0.55)  # rho range where the collarette is searched
COLLARETTE_BINS = 36             # 10 degrees per bin
LACUNA_DARK_DELTA = 10.0         # L* units darker than local background
LACUNA_MIN_AREA = 0.0006         # fraction of strip area
PIGMENT_DE = 14.0
PIGMENT_DB = 6.0                 # b* (yellow/orange) excess over background
PIGMENT_MIN_AREA = 0.00015
PIGMENT_MAX_AREA = 0.01
RING_MIN_EXTENT_DEG = 40.0       # a nerve ring arc must span at least this
RADIUS_MIN_HEIGHT = 0.35         # radius solaris must span this fraction of rho
