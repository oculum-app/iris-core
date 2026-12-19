#!/usr/bin/env bash
# Builds a small OpenCV xcframework (only core, imgproc, photo, geometry) for the Swift package:
#   Frameworks/opencv2.xcframework   (iOS device arm64 + simulator arm64/x86_64)
# It is a DYNAMIC framework (a real Mach-O dylib, flat iOS layout, Info.plist at the framework
# root). Xcode embeds and signs it in the app, which is the shape the App Store expects.
# Requires macOS with Xcode, cmake and python3. Takes ~10–20 minutes once.
set -euo pipefail
OPENCV_VERSION="${OPENCV_VERSION:-5.1.0}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/.opencv-build}"
OUT="$ROOT/Frameworks"

if [ -d "$OUT/opencv2.xcframework" ]; then
  echo "Frameworks/opencv2.xcframework already exists — delete it to rebuild."; exit 0
fi
mkdir -p "$WORK" "$OUT"
if [ ! -d "$WORK/opencv-$OPENCV_VERSION" ]; then
  git clone --depth 1 --branch "$OPENCV_VERSION" https://github.com/opencv/opencv.git "$WORK/opencv-$OPENCV_VERSION"
  # OpenCV's build scripts read the current branch name; a tag checkout is a detached HEAD
  git -C "$WORK/opencv-$OPENCV_VERSION" checkout -q -b "build-$OPENCV_VERSION"
fi

WITHOUT=""
# Keep core, imgproc, photo, geometry (+ flann, which geometry needs). Names cover OpenCV 5.x and 4.x.
for m in calib calib3d features features2d stereo ptcloud dnn gapi highgui imgcodecs ml objdetect stitching video videoio objc java python js ts world; do
  WITHOUT="$WITHOUT --without $m"
done

python3 "$WORK/opencv-$OPENCV_VERSION/platforms/apple/build_xcframework.py" \
  --out "$WORK/xc" \
  --dynamic \
  --iphoneos_deployment_target 15.0 \
  --iphoneos_archs arm64 \
  --iphonesimulator_archs arm64,x86_64 \
  --build_only_specified_archs \
  $WITHOUT || true
# With the Obj-C bindings disabled OpenCV's script fails on its last step (copying docs)
# after the xcframework is already written, so check the result instead of the exit code.
if [ ! -d "$WORK/xc/opencv2.xcframework" ]; then
  echo "OpenCV xcframework build failed"; exit 1
fi

# The simulator slice's Info.plist says iPhoneOS; make it say iPhoneSimulator.
for plist in "$WORK"/xc/opencv2.xcframework/ios-*simulator*/opencv2.framework/Info.plist; do
  /usr/libexec/PlistBuddy -c "Delete :CFBundleSupportedPlatforms" "$plist" || true
  /usr/libexec/PlistBuddy -c "Add :CFBundleSupportedPlatforms array" "$plist"
  /usr/libexec/PlistBuddy -c "Add :CFBundleSupportedPlatforms:0 string iPhoneSimulator" "$plist"
done

"$ROOT/scripts/verify_xcframework.sh" "$WORK/xc/opencv2.xcframework"

cp -R "$WORK/xc/opencv2.xcframework" "$OUT/"
echo "Done: $OUT/opencv2.xcframework"
