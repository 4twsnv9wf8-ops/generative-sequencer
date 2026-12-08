#!/bin/bash
# Renders every example in renders/ again from its scene: the .mid files (kept in the repository) and the
# .txt event logs beside them (not kept: they are made here). Run after a change to the engine.
#
#     tools/render-all.sh [path/to/genseq-render]      # default: build/genseq-render
set -e
cd "$(dirname "$0")/.."
R=${1:-build/genseq-render}
[ -x "$R" ] || { echo "no renderer at $R: build it first (README, Build)"; exit 1; }

render() {   # out-name scene [options…]
    local out=$1 scene=$2; shift 2
    "$R" "$scene" "$@" -o "renders/$out.mid" --log "renders/$out.txt" > /dev/null
    echo "renders/$out"
}

# the scenes, five minutes each
for mid in renders/*.mid; do
    name=$(basename "$mid" .mid)
    if [ -f "presets/$name.json" ]; then render "$name" "presets/$name.json" --minutes 5; fi
done

# the scripted performances (presets/performances: each names its scene and length in its header)
render breathing_ensemble_live presets/breathing_ensemble.json --minutes 5 --performance presets/performances/breathing_ensemble_live.json
render breathing_ensemble_transitions presets/breathing_ensemble.json --bars 56 --performance presets/performances/breathing_ensemble_transitions.json
render functional_drift_live presets/functional_drift.json --minutes 5 --performance presets/performances/functional_drift_live.json
render live_tintinnabuli_player presets/live_tintinnabuli.json --minutes 5 --performance presets/performances/live_tintinnabuli_player.json
render markov_answer_player presets/markov_answer.json --minutes 5 --performance presets/performances/markov_answer_player.json

# the Satie measurements
render satie/gnossienne_long_form presets/variants/gnossienne_long_form.json --minutes 5
python3 tools/satie/acceptance.py "$R"
python3 tools/satie/gravity_sweep.py "$R"
