#!/usr/bin/env bash
# Builds ci/consumer-app against IrisCore (local checkout or a published tag), for device and
# simulator, and checks what ends up inside the .app.
# Usage: scripts/check_consumer_app.sh local
#        IRIS_VERSION=1.0.2 scripts/check_consumer_app.sh url
set -euo pipefail
KIND="${1:?local or url}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
cp -R "$ROOT/ci/consumer-app/." "$WORK/"
if [ "$KIND" = local ]; then
  # point the local package at this checkout
  sed -i '' "s#path: ../..#path: $ROOT#" "$WORK/project-local.yml"
fi
command -v xcodegen >/dev/null || brew install xcodegen
cd "$WORK"
xcodegen generate --spec "project-$KIND.yml"

for dest in "generic/platform=iOS" "generic/platform=iOS Simulator"; do
  echo "== Building consumer app for $dest"
  rm -rf DerivedData
  xcodebuild -project Consumer.xcodeproj -scheme Consumer -configuration Release \
    -destination "$dest" -derivedDataPath DerivedData -clonedSourcePackagesDirPath SourcePackages \
    CODE_SIGNING_ALLOWED=NO build
  APP="$(find DerivedData/Build/Products -maxdepth 2 -name Consumer.app | head -1)"
  FW="$APP/Frameworks/opencv2.framework"
  [ -d "$FW" ] || { echo "FAIL: $FW is not embedded in the app"; exit 1; }
  [ -f "$FW/Info.plist" ] || { echo "FAIL: Info.plist not at framework root"; exit 1; }
  [ -z "$(find "$FW" -type l)" ] || { echo "FAIL: symlinks in embedded framework"; exit 1; }
  otool -l "$FW/opencv2" | grep -q LC_ID_DYLIB || { echo "FAIL: embedded opencv2 is not a Mach-O dylib"; exit 1; }
  echo "ok: $dest"
done
echo "Consumer app OK ($KIND)"
