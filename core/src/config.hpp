// Shared constants — a 1:1 copy of iris_pipeline/config.py. Change both together.
#pragma once

namespace iris::cfg {

constexpr const char* PIPELINE_VERSION = "0.1.0";
constexpr const char* SCHEMA = "iris-passport/1";

// Cascade / capture
constexpr double CROP_SCALE = 1.5;
constexpr int CROP_MAX_SIDE = 768;
constexpr int QUALITY_SIZE = 256;

// Quality gates
constexpr double MIN_SHARPNESS = 40.0;
constexpr double MAX_GLARE_FRACTION = 0.06;
constexpr double MAX_OCCLUSION = 0.25;
constexpr double MIN_IRIS_DIAMETER_PX = 120;
constexpr double LEVEL_DETAILED_PX = 600;
constexpr double LEVEL_BASIC_PX = 300;

// Segmentation
constexpr int SEG_SIZE = 256;
constexpr double PUPIL_RATIO_LO = 0.15, PUPIL_RATIO_HI = 0.75;
constexpr double LIMBUS_LO = 0.85, LIMBUS_HI = 1.15;
constexpr double LIMBUS_WIDE_LO = 0.70, LIMBUS_WIDE_HI = 1.45;
constexpr double CENTER_SEARCH = 0.10;
constexpr int GLARE_V = 235;
constexpr int GLARE_S = 60;

// Normalisation sizes (W x H)
constexpr int NORM_W_BASIC = 1024, NORM_H_BASIC = 128;
constexpr int NORM_W_DETAILED = 2048, NORM_H_DETAILED = 256;
constexpr int NORM_W_COLOR = 512, NORM_H_COLOR = 64;

// Features
constexpr int N_ZONES = 7;
constexpr int KMEANS_K = 3;
constexpr int KMEANS_ITERS = 12;
constexpr double HETEROCHROMIA_DE = 12.0;
constexpr double COLLARETTE_LO = 0.12, COLLARETTE_HI = 0.55;
constexpr int COLLARETTE_BINS = 36;
constexpr double LACUNA_DARK_DELTA = 10.0;
constexpr double LACUNA_MIN_AREA = 0.0006;
constexpr double PIGMENT_DE = 14.0;
constexpr double PIGMENT_DB = 6.0;
constexpr double PIGMENT_MIN_AREA = 0.00015;
constexpr double PIGMENT_MAX_AREA = 0.01;
constexpr double RING_MIN_EXTENT_DEG = 40.0;
constexpr double RADIUS_MIN_HEIGHT = 0.35;

}  // namespace iris::cfg
