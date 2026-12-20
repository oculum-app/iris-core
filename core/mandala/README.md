# Mandala generator

Turns one iris photo into a stylised **mandala** made of that eye's own colours and features: petal colours (per
sector, 4 radial bands), real bright fibres, the collarette outline, nerve rings (concentric furrows), lacunae
(dark gaps), pigment spots and pupil size. Dark night + gold line work.

It is a second function of the same package, next to the passport:

| | passport | mandala |
|---|---|---|
| C API | `iris_session_add_frame` + `iris_session_build_passport` | `iris_mandala_from_photo` (`iris_passport.h`), rest in `iris_mandala.h` |
| Swift | `IrisAnalyzer` | `IrisMandala` (`Sources/IrisCore/IrisMandala.swift`), also `IrisAnalyzer.makeMandala` |
| Kotlin | `app.oculum.iris.IrisAnalyzer` | `app.oculum.iris.IrisMandala` |

The iris and pupil are found by the same pipeline as the passport (`iris::find_iris`, landmarks optional). The generator
itself (`core/mandala/`) is pure C++17 with no OpenCV and includes its own anti-aliased rasteriser, so iOS and Android
draw identical pixels.

```
photo ──► find_iris ──► PolarMap (iris unrolled, eyelids/glints masked) ──► features (JSON, ~8 KB)
                                                                       └──► vector scene ──► SVG / RGBA raster
```

## Swift

```swift
let mandala = try IrisMandala(pixelBuffer: buffer, eye: .right, landmarks: mediapipePoints)   // petals: 32
let stored = mandala.featuresJSON            // keep this, drop the photo
let png = mandala.pngData(size: 2048)        // share in stories
let svg = mandala.svg(size: 1024)
let later = try IrisMandala(featuresJSON: stored)   // re-create without the photo
```

## Kotlin

```kotlin
IrisMandala.fromBitmap(photo, Eye.RIGHT, landmarks = mediapipeIrisAndEyelid).use { m ->
    val stored = m.featuresJson
    val bitmap = m.toBitmap(2048)
    val svg = m.svg(1024)
}
val again = IrisMandala.fromFeatures(stored)
```

## Privacy

The mandala and the features JSON contain only summary values (a few hundred colours, blob positions, arcs); the raw
photo cannot be reconstructed from them. Only the photo is biometric data — keep it on the device.

## Notes

- Angles: 0 = 12 o'clock, clockwise (same as the passport's clock convention, 1 hour = 30°).
- Same photo + same petals → byte-identical features and SVG (no randomness).
- Thresholds (lacuna −0.10 luma, spot +0.12 warmth, nerve ring −0.03 over ≥ 35°) were tuned on synthetic eyes only,
  like the rest of the pipeline; they need checking on real photos. See `docs/example_mandala.png`.
- Tests: `core/mandala/tests` (algorithm, C API, raster; no OpenCV: `cmake -S core/mandala -B build &&
  ./build/iris_mandala_tests`) and `core/tests/mandala_photo_test.cpp` (photo → iris → mandala, with the core build).
- Releasing: it ships with the existing `release-ios.yml` (Swift package) and the Android AAR — no separate publishing.
