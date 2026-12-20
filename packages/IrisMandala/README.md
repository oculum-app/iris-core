# IrisMandala

Turns an iris photo into a stylised **mandala** built from that eye's own colours and features:
petal colours (per sector, 4 radial bands), real bright fibres, the collarette outline, nerve rings (concentric
furrows), lacunae (dark gaps), pigment spots, pupil size. Dark night + gold line work, like the reference image.

Pure Swift, **no OpenCV and no other dependencies** — it is a separate Swift package so apps that only want the
picture don't pull the OpenCV xcframework. iOS 15+, macOS 12+, and Linux (SVG output only).

```
photo ──► PolarMap (iris unrolled, eyelids/glints masked) ──► MandalaFeatures (Codable, ~10 KB)
                                                          └──► MandalaScene (vector) ──► SVG / CGImage / PNG
```

## Use

```swift
import IrisMandala

let gen = MandalaGenerator()                       // MandalaOptions: petals (default 32), style, …
let image = RGBAImage(pixelBuffer: buffer)!        // or RGBAImage(cgImage:)
let geometry = IrisGeometry(centerX: report.irisCenter.x, centerY: report.irisCenter.y,
                            irisRadius: Double(report.irisRadius), pupilRadius: pupilRatio * Double(report.irisRadius))

let features = try gen.features(from: image, geometry: geometry)   // store THIS, then discard the photo
let scene = gen.scene(from: features)
let png = scene.pngData(size: 2048)                                // share in stories
let svg = scene.svg(size: 1024)                                    // any platform
```

`IrisFrameReport` (iris-core's `IrisAnalyzer`) already gives `irisCenter` and `irisRadius`; the pupil radius is
`pupil_iris_ratio` from the passport × iris radius. Any other detector works too — the package only needs the geometry.

## Privacy

The mandala and `MandalaFeatures` contain only summary values (a few hundred colours, blob positions, arcs). The raw
photo cannot be reconstructed from them. Only the photo itself is biometric data — keep it on the device.

## Notes

- Angles: 0 = 12 o'clock, clockwise (same as the passport's clock convention, 1 hour = 30°).
- Same photo + same options → byte-identical output (no randomness).
- Thresholds (lacuna −0.10 luma, spot +0.12 warmth, nerve ring −0.03 over ≥ 35°) were tuned on synthetic eyes only,
  like the rest of the pipeline; they need checking on real photos. See `docs/example_mandala.png`
  (made from `docs/example_input_synthetic.jpg`).
- `swift run mandala-cli eye.ppm out.svg cx cy irisR pupilR [petals]` for desktop experiments.
