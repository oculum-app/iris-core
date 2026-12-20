#!/usr/bin/env bash
# xcodebuild with a retry for one known Xcode race: right after "Resolve Package Graph" it can fail with
#   xcodebuild: error: The workspace named "..." does not contain a scheme named "..."
# although `xcodebuild -list` shows the scheme. Any other failure is returned immediately.
set -uo pipefail
for attempt in 1 2 3 4; do
  log=$(mktemp)
  xcodebuild "$@" 2>&1 | tee "$log"
  rc=${PIPESTATUS[0]}
  if [ "$rc" -eq 0 ]; then rm -f "$log"; exit 0; fi
  if grep -q "does not contain a scheme named" "$log" && [ "$attempt" -lt 4 ]; then
    echo "::warning::xcodebuild scheme race (attempt $attempt), retrying"
    rm -f "$log"; sleep $((attempt * 5)); continue
  fi
  rm -f "$log"; exit "$rc"
done
