// genseq — scene files: configuration parsing and runtime-state save/restore (§14).
#pragma once
#include <string>
#include "genseq/engine.hpp"
#include "genseq/json.hpp"

namespace genseq {

constexpr int kSchemaVersion = 1;

// Configuration (what the user built). Returns false with a message on error.
bool parseScene(const Json& j, SceneConfig& out, std::string* error);
bool loadSceneFile(const std::string& path, SceneConfig& out, Json* raw, std::string* error);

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
