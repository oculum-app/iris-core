# IrisMandala

Turns an iris photo into a stylised **mandala** built from that eye's own colours and features:
petal colours (per sector, 4 radial bands), real bright fibres, the collarette outline, nerve rings (concentric
furrows), lacunae (dark gaps), pigment spots, pupil size. Dark night + gold line work, like the reference image.

## One algorithm, two platforms

The whole algorithm lives in a **pure C++17 core with no dependencies (no OpenCV)**: `Sources/CIrisMandala`
(C API in `include/iris_mandala.h`). It includes its own small anti-aliased rasteriser, so iOS and Android draw
the same pixels.

| Platform | Wrapper |
|---|---|
| iOS / macOS | this Swift package: `Mandala` (SwiftPM target `IrisMandala` → C target `CIrisMandala`) |
| Android | `android/iris-core`: Kotlin `app.oculum.iris.IrisMandala` + JNI `iris_mandala_jni.cpp` (CMake picks up the same C++ sources) |
| Desktop / tests | `cmake -S Sources/CIrisMandala -B build && ./build/iris_mandala_tests` (`iris_mandala_cli` for experiments) |

It is a separate package (not a target of the root `Package.swift`) so apps that only want the picture don't pull
the OpenCV xcframework. Keep it under `packages/` — a nested package in the repo root broke root `xcodebuild` in CI.

```
photo ──► PolarMap (iris unrolled, eyelids/glints masked) ──► features (JSON, ~8 KB)
                                                          └──► vector scene ──► SVG / RGBA raster
```

## Swift

```swift
import IrisMandala

let image = RGBAImage(pixelBuffer: buffer)!        // or RGBAImage(cgImage:)
let geometry = IrisGeometry(centerX: report.irisCenter.x, centerY: report.irisCenter.y,
                            irisRadius: Double(report.irisRadius), pupilRadius: pupilRatio * Double(report.irisRadius))
let mandala = try Mandala(image: image, geometry: geometry)      // petals: 32 by default
let stored = mandala.featuresJSON                                // keep this, drop the photo
let png = mandala.pngData(size: 2048)                            // share in stories
let svg = mandala.svg(size: 1024)
let later = try Mandala(featuresJSON: stored)                    // re-create without the photo
```

## Kotlin

```kotlin
IrisMandala.fromBitmap(photo, MandalaGeometry(cx, cy, irisR, pupilR)).use { m ->
    val stored = m.featuresJson
    val bitmap = m.toBitmap(2048)
    val svg = m.svg(1024)
}
val again = IrisMandala.fromFeatures(stored)
```

`IrisFrameReport` (Swift) / `FrameResult` (Kotlin) of iris-core already give the iris centre and radius; the pupil radius
is `pupil_iris_ratio` from the passport × iris radius. Any other detector works too.

## Privacy

The mandala and the features JSON contain only summary values (a few hundred colours, blob positions, arcs); the raw
photo cannot be reconstructed from them. Only the photo is biometric data — keep it on the device.

## Notes

- Angles: 0 = 12 o'clock, clockwise (same as the passport's clock convention, 1 hour = 30°).
- Same photo + same petals → byte-identical features and SVG (no randomness).
- Thresholds (lacuna −0.10 luma, spot +0.12 warmth, nerve ring −0.03 over ≥ 35°) were tuned on synthetic eyes only,
  like the rest of the pipeline; they need checking on real photos. See `docs/example_mandala.png`.
- Tests: `Tests/cpp` (algorithm, C API, raster) and `Tests/IrisMandalaTests` (Swift API).
