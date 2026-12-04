// genseq — scene files: configuration parsing and runtime-state save/restore (§14).
#pragma once
#include "genseq/host_c.h"
#include <string>
#include "genseq/engine.hpp"
#include "genseq/json.hpp"

namespace genseq {

constexpr int kSchemaVersion = 1;

// Configuration (what the user built). Returns false with a message on error.
bool parseScene(const Json& j, SceneConfig& out, std::string* error);
// A scene file may be a variant of another: "basedOn": "satie_gnossienne" (a path relative to the
// file, ".json" optional), and the rest of the file is a merge patch over that scene (mergePatch).
// `raw` receives the resolved scene.
bool loadSceneFile(const std::string& path, SceneConfig& out, Json* raw, std::string* error);
bool resolveSceneFile(const std::string& path, Json& out, std::string* error);

// Merge patch (RFC 7386) with one extension: "voices" arrays merge by voice id. A voice in the patch
// with an id the target has is patched; a new id is appended; {"id": "x", "remove": true} deletes x.
Json mergePatch(const Json& target, const Json& patch);
// The patch that turns `base` into `scene`, with "basedOn": baseName: what a saved variant stores.
Json variantPatch(const Json& base, const Json& scene, const std::string& baseName);
// `scene` with the voices of `other` added (the preset browser's "Add voices"). The harmony, tempo and
// everything else stay `scene`'s. An id already taken is renamed (mel → mel2), and references to it
// inside the added voices follow; a MIDI channel already used on the same port moves to the lowest free
// one. `renamed` (optional) lists "old→new" for each change. False when the voices would exceed 16.
bool addVoices(const Json& scene, const Json& other, Json& out, std::vector<std::string>* renamed, std::string* error);

// Save as: the scene rewritten with what the snapshot shows was set live (live_scene.cpp).
Json sceneWithLive(const Json& scene, const gs_snapshot& s, const std::string& name);

// A voice from another scene, with the voices it names (its source, its leader); ids and channels that
// clash are moved (as addVoices). And a voice taken out (refused while another voice names it).
bool sceneAddVoice(const Json& scene, const Json& from, const std::string& id, Json& out, std::string* err);
bool sceneRemoveVoice(const Json& scene, const std::string& id, Json& out, std::string* err);

// What a Turing, cellular or Markov voice has become as it played, for Save to write.
struct VoiceLiveState {
    bool regMoved = false; uint64_t reg = 0;                 // the Turing register now (turing.initial)
    bool caMoved = false; int caRows = 0, caWidth = 0;       // the cellular generation now (cellular.start)
    std::array<uint64_t, kMaxCellRows> ca{};
    bool mkMoved = false; MarkovModel mk;                    // what the Markov chain has learned (markov.model)
    bool known = false;                                      // read from the voice (else: leave the definition's take alone)
    bool takeOn = false; MusicalTime takePeriod = 0, barLen = 0;   // a take playing in the voice's place (take)
    FixedVector<TakeNote, kMaxTake> take;
    bool motifMoved = false; FixedVector<MotifSeq, kMaxMotifs> motif;   // motifs as they stand after drift (motif.notes / motifs)
};
Json withLiveState(const Json& voice, const VoiceLiveState& st);

// A voice's definition with its pattern written out as it now stands (pitch as degrees; for the steps
// engine also rhythm, velocity and gate), so a saved scene plays it again.
Json withPattern(const Json& voice, const Pattern& p, EngineType engine);

// Runtime state (exact continuation). Restores onto an engine prepared from
// the same configuration.
Json saveRuntimeState(const Engine& e);
// A voice's captured take as a scene "take" block ({"bars", "notes"}), to write it into the scene for good.
// Null when the voice has no take.
Json takeJson(const Engine& e, int voice);

// A scripted performance: interface commands at given times, for rendering and tests.
// [{ "bar": 9, "beat": 1, "do": "advance" | "select" | "hold" | "resume" | "resolve" | "tension" |
//    "rate" | "key" | "follow", "quantize": "now" | "beat" | "bar" | "chord" | "phrase",
//    "chord": "IV", "value": 0.8, "tonic": "D", "scale": "dorian", "voice": "id", "mode": "fixed" }]
// A performance step: a command, or (input) a MIDI message as if played on an input.
// A performance step: a command, or (input) a MIDI message as if played on an input, or (scenePath)
// a transition to another scene file, prepared by the caller when its time comes.
struct TimedCommand { MusicalTime at; Command cmd; bool input = false; InputEvent ev{}; std::string scenePath{}; TransitionConfig tx{}; };
bool parsePerformance(const Json& j, const Engine& e, std::vector<TimedCommand>& out, std::string* error);
bool loadRuntimeState(Engine& e, const Json& j, std::string* error);

// Parse "1/16", "1/8.", "1/8t", "3/16" → MusicalTime.
bool parseDuration(std::string_view s, MusicalTime& out);
bool readFile(const std::string& path, std::string& out);

} // namespace genseq
