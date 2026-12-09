#!/bin/bash
set -euo pipefail

BEFORE=$1
AFTER=$2
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
mkdir -p "$WORK/include"
cp "$ROOT/src/node_api.h" "$ROOT/src/node_api_types.h" "$ROOT/src/js_native_api.h" "$ROOT/src/js_native_api_types.h" "$WORK/include/"
SDK=$(xcrun --sdk iphonesimulator --show-sdk-path)

for variant in before after; do
  if [ "$variant" = before ]; then DIR=$BEFORE; else DIR=$AFTER; fi
  xcrun --sdk iphonesimulator clang -target "$(uname -m)-apple-ios13.0-simulator" -isysroot "$SDK" -O2 \
    -I "$WORK/include" -F "$DIR" -framework NodeMobile -Wl,-rpath,"$DIR" \
    -o "$WORK/smoke-$variant" "$ROOT/tools/ios-smoke/smoke.c"
done

UDID=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
found = []
for runtime, devices in json.load(sys.stdin)["devices"].items():
    if ".SimRuntime.iOS-" not in runtime:
        continue
    version = tuple(int(part) for part in runtime.split(".SimRuntime.iOS-")[1].split("-"))
    found += [(version, d["udid"]) for d in devices if d["name"].startswith("iPhone")]
print(max(found)[1] if found else "")
')
test -n "$UDID"
xcrun simctl bootstatus "$UDID" -b

: > "$WORK/results"
for round in 1 2 3 4 5 6 7; do
  for variant in before after; do
    if ! out=$(xcrun simctl spawn "$UDID" "$WORK/smoke-$variant" "$ROOT/tools/ios-smoke/smoke.js" 2>&1); then
      echo "$out"
      echo "::error::smoke test failed: $variant, round $round"
      exit 1
    fi
    echo "$out" | sed "s/^/$variant $round | /"
    if ! grep -q '^smoke: node_rc 0 pongs 3$' <<< "$out" || ! grep -q '^smoke: ok ' <<< "$out"; then
      echo "::error::smoke test output incomplete: $variant, round $round"
      exit 1
    fi
    premain=$(sed -n 's/^smoke: premain_ms //p' <<< "$out")
    boot=$(sed -n 's/.*bootstrap_ms \([0-9.]*\).*/\1/p' <<< "$out")
    rss=$(sed -n 's/.*rss_mb \([0-9.]*\).*/\1/p' <<< "$out")
    echo "$variant $premain $boot $rss" >> "$WORK/results"
  done
done

python3 - "$WORK/results" <<'EOF'
import os, statistics, sys
rows = [line.split() for line in open(sys.argv[1])]
def median(variant, column):
    return statistics.median(float(row[column]) for row in rows if row[0] == variant)
line = ", ".join(f"{name} {median('before', i):.1f} -> {median('after', i):.1f}"
                 for i, name in ((1, "premain_ms"), (2, "bootstrap_ms"), (3, "rss_mb")))
print(f"::notice title=Simulator smoke test, median of 7::{line}")
summary = os.environ.get("GITHUB_STEP_SUMMARY")
if summary:
    with open(summary, "a") as f:
        f.write(f"Simulator smoke test, median of 7: {line}\n")
EOF
