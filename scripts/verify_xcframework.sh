#!/usr/bin/env bash
# Checks that an opencv2.xcframework is consumable by iOS apps without workarounds:
#   - flat (shallow) framework layout: Info.plist and the binary at the framework root
#   - no symlinks at all (SwiftPM rejects dangling ones, iOS bundles must not have Versions/)
#   - Info.plist has CFBundleExecutable, MinimumOSVersion and the right CFBundleSupportedPlatforms
#   - the binary is a dynamic library with an @rpath install name (not a static archive)
#   - the xcframework Info.plist BinaryPath entries point at opencv2.framework/opencv2
# Usage: scripts/verify_xcframework.sh [path/to/opencv2.xcframework]
set -euo pipefail
XC="${1:-$(cd "$(dirname "$0")/.." && pwd)/Frameworks/opencv2.xcframework}"
fail() { echo "FAIL: $*" >&2; exit 1; }
[ -d "$XC" ] || fail "$XC not found"

[ -z "$(find "$XC" -type l -print)" ] || fail "symlinks found: $(find "$XC" -type l -print | head)"
[ -z "$(find "$XC" -name Versions -print)" ] || fail "macOS-style Versions/ directory found"

PB=/usr/libexec/PlistBuddy
count=0
for fw in "$XC"/*/opencv2.framework; do
  slice="$(basename "$(dirname "$fw")")"
  count=$((count + 1))
  [ -f "$fw/Info.plist" ] || fail "$slice: Info.plist missing at framework root"
  [ -f "$fw/opencv2" ] || fail "$slice: binary missing at framework root"
  [ -d "$fw/Headers" ] || fail "$slice: Headers missing"
  [ "$($PB -c 'Print :CFBundleExecutable' "$fw/Info.plist")" = "opencv2" ] || fail "$slice: CFBundleExecutable != opencv2"
  $PB -c 'Print :MinimumOSVersion' "$fw/Info.plist" >/dev/null || fail "$slice: MinimumOSVersion missing"
  platform="$($PB -c 'Print :CFBundleSupportedPlatforms:0' "$fw/Info.plist")"
  case "$slice" in
    *simulator*) [ "$platform" = "iPhoneSimulator" ] || fail "$slice: CFBundleSupportedPlatforms is $platform" ;;
    *)           [ "$platform" = "iPhoneOS" ] || fail "$slice: CFBundleSupportedPlatforms is $platform" ;;
  esac
  otool -l "$fw/opencv2" | grep -q LC_ID_DYLIB || fail "$slice: binary is not a dynamic library (static archive?)"
  name="$(otool -D "$fw/opencv2" | tail -1)"
  [ "$name" = "@rpath/opencv2.framework/opencv2" ] || fail "$slice: install name is $name"
  echo "ok: $slice"
done
[ "$count" -ge 2 ] || fail "expected a device and a simulator slice, found $count"
grep -q "opencv2.framework/Versions" "$XC/Info.plist" && fail "xcframework Info.plist still points into Versions/"
grep -q "<string>opencv2.framework/opencv2</string>" "$XC/Info.plist" || fail "xcframework Info.plist BinaryPath is not opencv2.framework/opencv2"
echo "xcframework layout OK"
