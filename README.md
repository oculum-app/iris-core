# iris-core

On-device iris analysis for the Oculum app. Camera frames of an eye go in, an **iris passport** (`iris-passport/1` JSON) comes out. Only this JSON is sent to the server for interpretation; the photo never leaves the phone.

One C++17 core (OpenCV `core` + `imgproc` + `photo` only) is shared by both platforms:

| Platform | What you use | Where |
|---|---|---|
| iOS | Swift Package `IrisCore`, class `IrisAnalyzer` | `Package.swift`, `Sources/IrisCore/` |
| Android | Gradle library module `:iris-core`, class `app.oculum.iris.IrisAnalyzer` | `android/` |
| Desktop | `iris_cli` for tests without a phone | `core/cli/` |
| Reference | Python prototype the core was ported from, golden tests, Colab notebook | `reference/` |

```
core/include/iris/iris_passport.h   C API (what Swift and JNI call)
core/src/iris_core.cpp              the algorithm
core/src/config.hpp                 all thresholds (keep in sync with reference/iris_pipeline/config.py)
Sources/IrisCore/IrisAnalyzer.swift Swift API (passport)
Sources/IrisCore/IrisMandala.swift  Swift API (mandala art)
core/mandala/                       mandala generator (pure C++, no OpenCV), see core/mandala/README.md
android/iris-core/                  JNI bridge + Kotlin API
reference/                          Python prototype, synthetic test eyes, parity tests
```

## How the API works

One analysis = one `IrisAnalyzer`. Feed it frames (a burst of 3–8 per eye is best), show the per-frame hint, then take the passport.

* **Frame result:** `accepted`, `hints` (`closer`, `hold_still`, `less_light`, `open_eye_wider`, `iris_not_found`), and the iris circle in frame pixels, so you can draw the green guide ring on the preview.
* **Landmarks (optional):** when the whole face is in view, run MediaPipe Face Landmarker natively and pass the 5 iris + 16 eyelid points (indices are in `IrisLandmarkIndices` / `IrisAnalyzer.landmarksFrom`). For macro close-ups of one eye, pass nothing. The core then finds the pupil and the iris by itself.
* **Front camera:** pass `mirrored = true`.
* **Threading:** one analyzer per analysis, used from one thread or queue.
* **Speed:** ~0.1 s per frame on a laptop CPU. The output is deterministic: the same frames always give the same passport.

### iOS (Swift Package)

```bash
./scripts/build_opencv_xcframework.sh      # once, ~10–20 min: Frameworks/opencv2.xcframework (core/imgproc/photo/geometry only; dynamic, flat iOS layout)
```
In Xcode: **File → Add Package Dependencies… → Add Local…** and pick this folder, then add the `IrisCore` library to the app target.

```swift
import IrisCore

let analyzer = IrisAnalyzer()
// AVCaptureVideoDataOutput with kCVPixelFormatType_32BGRA
func captureOutput(_ output: AVCaptureOutput, didOutput sample: CMSampleBuffer, from c: AVCaptureConnection) {
    guard let pb = CMSampleBufferGetImageBuffer(sample) else { return }
    let r = try? analyzer.addFrame(pb, eye: .right, landmarks: nil, mirrored: false)
    // r?.accepted, r?.hints, r?.irisCenter / r?.irisRadius for the overlay
}
let passportJSON = analyzer.buildPassport()
```

The xcframework is not committed (`Frameworks/` is git-ignored), so `main` only works as a local package.

**Use it by URL (released versions).** In Xcode: **File → Add Package Dependencies…**, enter `https://github.com/oculum-app/iris-core`, pick a version, and add `IrisCore` to the app target. Or in `Package.swift`: `.package(url: "https://github.com/oculum-app/iris-core", from: "0.1.0")`. While the repo is private, each developer needs read access and must be signed in to GitHub in Xcode (Settings → Accounts).

**Depend on a tagged release, not on `main`.** `main` points the OpenCV binary at a local path (`Frameworks/`, built by the script above) for development. Only tags (`v1.0.2`, ...) point at a downloadable zip.

OpenCV is shipped as a **dynamic** framework (a real Mach-O dylib in the flat iOS layout). Xcode embeds and signs it in your app under `Frameworks/`; no extra build step or script is needed.

**Cut a release** (maintainers): GitHub → Actions → *Release iOS* → *Run workflow* → enter a version like `0.1.0`. The workflow builds the xcframework, checks its layout, builds a small consumer app against it, uploads the zip, creates the tag (on a commit whose `Package.swift` points at that asset by URL + checksum) and finally builds the consumer app again from the published tag. Tags are never moved; fix problems with a new version. `main` keeps the local `path:` for development.

### Android (library module)

1. Download and unpack `opencv-5.1.0-android-sdk.zip` from [OpenCV releases](https://github.com/opencv/opencv/releases).
2. Create `android/local.properties` with `opencv.sdk.dir=/path/to/OpenCV-android-sdk`. An `OPENCV_ANDROID_SDK` environment variable works too.
3. Build the AAR: `cd android && ./gradlew :iris-core:assembleRelease`. You can also include the module in the app project: `include(":iris-core")` with `project(":iris-core").projectDir = file("<path>/iris-core/android/iris-core")`.

```kotlin
import app.oculum.iris.*

IrisAnalyzer().use { analyzer ->
    val r = analyzer.addFrame(bitmap, Eye.RIGHT)          // or the RGBA ByteArray overload
    if (!r.accepted) showHint(r.hints)
    // with MediaPipe: landmarks = IrisAnalyzer.landmarksFrom({ face[it].x() }, { face[it].y() }, Eye.RIGHT, w, h)
    val passportJson = analyzer.buildPassport()
}
```
ABIs: `arm64-v8a`, `armeabi-v7a`; `minSdk 24`.

### Desktop test (no phone needed)

```bash
# macOS: brew install opencv cmake   (Homebrew ships OpenCV 5.x, the target version)
# Ubuntu: sudo apt install libopencv-dev cmake g++   (OpenCV 4.x, also supported)
cmake -S core -B core/build -DCMAKE_BUILD_TYPE=Release && cmake --build core/build -j
core/build/iris_cli --right r1.jpg r2.jpg r3.jpg --left l1.jpg l2.jpg -o passport.json
```
For whole-face photos, compute MediaPipe landmarks on the desktop first: `python reference/tools/landmarks_to_json.py face.jpg -o lm.json`, then add `--landmarks lm.json`.

Synthetic eyes with known features and the parity check against the Python reference:
```bash
pip install -r reference/requirements.txt
python reference/tests/test_synthetic.py                              # golden tests (Python)
python reference/tests/compare_cpp_python.py --cli core/build/iris_cli
```

## Mandala art

Besides the passport the package can turn one eye photo into a stylised mandala made of that eye's own colours and
features. Swift: `IrisMandala(pixelBuffer:eye:landmarks:)` (or `IrisAnalyzer.makeMandala`), Kotlin:
`IrisMandala.fromBitmap(bitmap, Eye.RIGHT)`. Same C++ core, same pixels on both platforms; the stored
`featuresJSON` (~8 KB) has no photo pixels. Details: [core/mandala/README.md](core/mandala/README.md).

## Passport

The schema is `reference/passport.schema.json`, and an example is `reference/samples/passport_example.json`. Positions are `clock` (12 at the top, clockwise as seen on the photo) × `zone` (1 at the pupil … 7 at the limbus). Every label has a stable English key for the knowledge base and a Ukrainian label for the UI.

## Status

* Target OpenCV version: **5.1.0** (iOS xcframework, Android SDK, CI). OpenCV 5 moved `contourArea`, `arcLength` and `minEnclosingCircle` to the `geometry` module; CMake adds it automatically for 5.x, and the code still builds with OpenCV 4.x.
* The C++ core is built and tested on Linux with OpenCV 5.1.0 and 4.6. It compiles with no warnings under `-Wall -Wextra` and runs clean under ASan/UBSan. On 12 synthetic cases it matches the Python reference, except one borderline collarette-break value.
* The Swift and Kotlin wrappers have not been compiled yet in Xcode or Android Studio. The CI workflow (`.github/workflows/ci.yml`) builds the AAR and the Swift package on GitHub runners.
* The thresholds were tuned on synthetic eyes. Re-tune `core/src/config.hpp` and `reference/iris_pipeline/config.py` together on real phone photos.
