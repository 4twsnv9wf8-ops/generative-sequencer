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
bool loadRuntimeState(Engine& e, const Json& j, std::string* error);

// Parse "1/16", "1/8.", "1/8t", "3/16" → MusicalTime.
bool parseDuration(std::string_view s, MusicalTime& out);
bool readFile(const std::string& path, std::string& out);

} // namespace genseq
