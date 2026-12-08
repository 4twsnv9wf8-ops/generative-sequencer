#!/bin/bash
# Scene identity (docs/STARTING_POINTS.md §12): the pieces kept in tests/golden/ensemble are opened in the app (a
# debug build, in the simulator named by $SIM or the first booted one), and the calls it makes to the engine for
# each section are compared with the tapes kept there. Prints "fixtures: same" or the tapes that differ.
# The core test (genseq-tests compatibility) checks that the kept tapes still play the same.
set -e
cd "$(dirname "$0")/.."
SIM=${SIM:-$(xcrun simctl list devices booted | grep -Eo '[0-9A-F-]{36}' | head -1)}
[ -n "$SIM" ] || { echo "no booted simulator (set SIM)"; exit 1; }
xcodebuild -project apple/App/Numerus.xcodeproj -scheme NumerusUITests -destination "id=$SIM" -derivedDataPath .build/xcode-uitest build-for-testing 2>&1 | grep -E "error:|TEST BUILD"
xcrun simctl install "$SIM" .build/xcode-uitest/Build/Products/Debug-iphonesimulator/Numerus.app
OUT=$(mktemp -d /tmp/numerus-fixtures-XXXX)
xcrun simctl launch --console-pty --terminate-running-process "$SIM" studio.numerus.Numerus \
    -fixtures "$OUT" -fixturePieces "$PWD/tests/golden/ensemble" -freshEnsemble 2>&1 | grep -a "FIXTURES"
bad=0
for t in tests/golden/ensemble/*.tape; do
    n=$(basename "$t")
    if ! cmp -s "$t" "$OUT/$n"; then echo "differs: $n"; bad=1; fi
done
[ $bad -eq 0 ] && echo "fixtures: same" || echo "fixtures: see $OUT"
