// The gate set outright (VoiceConfig::noteGate, VoicePerf::Gate): the share of each note's value that sounds,
// whatever gate the note was written with; past the whole value the notes overlap; the Length scale still applies
// over it; 0 returns to the notes as written.
#include <map>
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/json.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
SceneConfig scene(const char* text) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
OutBuffer& buf() { static OutBuffer b; return b; }
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96)); buf().clear(); e.render(t, buf());
        all.insert(all.end(), buf().begin(), buf().end());
    }
    return all;
}
void cmd(Engine& e, const Command& c) { buf().clear(); e.apply(c, buf()); }
// The lengths of the notes begun on a channel (0-based) at or after `from`.
std::vector<MusicalTime> lengths(const std::vector<OutEvent>& ev, int ch, MusicalTime from) {
    std::map<int, MusicalTime> open;
    std::vector<MusicalTime> out;
    for (const auto& x : ev) {
        if ((x.status & 0x0F) != ch) continue;
        const int kind = x.status & 0xF0;
        if (kind == 0x90 && x.d2 > 0) open[x.d1] = x.time;
        else if (kind == 0x80 || kind == 0x90) {
            auto it = open.find(x.d1);
            if (it == open.end()) continue;
            if (it->second >= from) out.push_back(x.time - it->second);
            open.erase(it);
        }
    }
    return out;
}
bool all(const std::vector<MusicalTime>& ls, MusicalTime want) {
    if (ls.empty()) return false;
    for (auto l : ls) if (l < want - kTick || l > want + kTick) return false;
    return true;
}
constexpr MusicalTime kEighth = noteValue(1, 8);
constexpr MusicalTime kBar = 4 * kQuarter;
// two voices of eighths, written with different gates; distinct pitches, so overlapping notes do not cut each other
const char* kTwo = R"({ "seed": 5, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
    { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "gate": 0.3, "pattern": { "pitch": [0, 2, 4, 6], "rhythm": "x" } },
    { "id": "b", "engine": "steps", "channel": 2, "step": "1/8", "gate": 0.9, "pattern": { "pitch": [1, 3, 5, 7], "rhythm": "x" } } ] })";
} // namespace

TEST_CASE("gate: as written until set; set outright it is the same share of the value whatever was written") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(kTwo), &err));
    auto ev = renderTo(e, kBar);
    CHECK(all(lengths(ev, 0, 0), kEighth * 300 / 1000));
    CHECK(all(lengths(ev, 1, 0), kEighth * 900 / 1000));
    for (int v : {0, 1}) cmd(e, {CommandType::SetVoicePerf, static_cast<int8_t>(v), static_cast<int32_t>(VoicePerf::Gate), 500, 0});
    ev = renderTo(e, 3 * kBar);
    CHECK(all(lengths(ev, 0, 2 * kBar), kEighth / 2));
    CHECK(all(lengths(ev, 1, 2 * kBar), kEighth / 2));
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Gate), 0, 0});      // as written again
    ev = renderTo(e, 5 * kBar);
    CHECK(all(lengths(ev, 0, 4 * kBar), kEighth * 300 / 1000));
    CHECK(all(lengths(ev, 1, 4 * kBar), kEighth / 2));
}

TEST_CASE("gate: past the whole value the notes overlap; Length scales over it; the range is held") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(kTwo), &err));
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Gate), 1250, 0});
    auto ev = renderTo(e, 2 * kBar);
    CHECK(all(lengths(ev, 0, kBar), kEighth * 1250 / 1000));                                    // legato: into the next
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Gate), 400, 0});
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Length), 1500, 0});
    ev = renderTo(e, 4 * kBar);
    CHECK(all(lengths(ev, 0, 3 * kBar), kEighth * 600 / 1000));
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Gate), 5000, 0});
    CHECK_EQ(e.voice(0).cfg.noteGate, 1500);
    cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Gate), 1, 0});
    CHECK_EQ(e.voice(0).cfg.noteGate, 50);
}

TEST_CASE("gate: written in the scene as noteGate; a canon's notes are a share of its source's") {
    const char* text = R"({ "seed": 5, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "gate": 0.3, "noteGate": 0.8, "pattern": { "pitch": [0, 2, 4, 6], "rhythm": "x" } },
        { "id": "c", "engine": "canon", "channel": 2, "noteGate": 0.5, "canon": { "source": "a", "delay": "1 beats", "octave": 1 } } ] })";
    Engine e; std::string err; REQUIRE(e.prepare(scene(text), &err));
    CHECK_EQ(e.voice(0).cfg.noteGate, 800);
    const auto ev = renderTo(e, 3 * kBar);
    CHECK(all(lengths(ev, 0, 0), kEighth * 800 / 1000));
    CHECK(all(lengths(ev, 1, kBar), kEighth * 400 / 1000));                                     // half of its source's
}
