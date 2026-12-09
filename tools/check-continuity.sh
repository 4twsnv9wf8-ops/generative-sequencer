#!/bin/bash
# Continuity across sections (docs/SECTION_HARMONY.md §14): the kept 10-sections piece is played straight through its
# four sections (only their chords differ) and recorded, then its first section unbroken for as long; the voices are
# compared (tools/continuity_compare.py). A debug build, in the simulator named by $SIM or the first booted one; it
# plays in real time (about a minute). Prints "continuity: same" or the voices that differ.
cd "$(dirname "$0")/.."
SIM=${SIM:-$(xcrun simctl list devices booted | grep -Eo '[0-9A-F-]{36}' | head -1)}
[ -n "$SIM" ] || { echo "no booted simulator (set SIM)"; exit 1; }
if [ "$1" != "--no-build" ]; then
    xcodebuild -project apple/App/Numerus.xcodeproj -scheme NumerusUITests -destination "id=$SIM" -derivedDataPath .build/xcode-uitest build-for-testing 2>&1 | grep -E "error:|TEST BUILD"
fi
xcrun simctl install "$SIM" .build/xcode-uitest/Build/Products/Debug-iphonesimulator/Numerus.app
OUT=$(mktemp -d /tmp/numerus-continuity-XXXX)
for run in form ref changed; do      # each from a fresh launch
    xcrun simctl launch --console-pty --terminate-running-process "$SIM" studio.numerus.Numerus \
        -continuity "$OUT" -continuityRun $run -fixturePieces "$PWD/tests/golden/ensemble" -freshEnsemble 2>&1 | grep -a "CONTINUITY"
done
# 1. every voice but the Chords player goes on through the sections: when its notes fall must not change. Their
#    pitches follow the chords, which differ by section, so only the onsets are judged.
python3 -I tools/continuity_compare.py "$OUT" --onsets Melody --onsets Phase --onsets Ostinato --onsets Pulse; a=$?
# 2. B with a line of its own (arriving at bar 6): the melody, and the Phase player following it, take the new line
#    by the bar after it arrives; the ostinato and the Pulse go on as they were.
python3 -I tools/continuity_compare.py "$OUT" --form changed.mid --ref form.mid --enters Melody 6 7 --enters Phase 6 7 \
    --onsets Ostinato --onsets Pulse; b=$?
[ $a -eq 0 ] && [ $b -eq 0 ] && echo "continuity: all same" || { echo "continuity: FAILED"; exit 1; }
