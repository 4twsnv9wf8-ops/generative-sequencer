// Macro modulation: an LFO or random modulator on each macro, on top of where it is set.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "genseq/engine.hpp"
#include "genseq/host.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
SceneConfig parse(const std::string& text, std::string* why = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (why) *why = e; else std::printf("  parse: %s\n", e.c_str()); }
    return sc;
}
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96));
        buf.clear();
        e.drainCommands(buf);
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
const MusicalTime bar = 4 * kQuarter;
MusicalTime bars(double b) { return static_cast<MusicalTime>(b * static_cast<double>(bar)); }
std::string scene(const char* macros) {
    return std::string(R"({ "seed": 5, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.6 } },
        { "id": "b", "engine": "turing", "channel": 2, "step": "1/8" } ], "macros": )") + macros + " }";
}
} // namespace

TEST_CASE("macro modulation: a sine on density swings it around where it is set, in time with the bars") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(scene(R"({ "density": { "value": 0.5, "lfo": { "shape": "sine", "period": "4 bars", "depth": 0.6 } } })")), &err));
    auto at = [&](double b) { renderTo(e, bars(b)); return e.macroLive(Macro::Density); };
    CHECK_EQ(at(0), 500);
    CHECK(std::abs(at(1) - 800) <= 2);              // a quarter of the period: the peak, +0.3
    CHECK(std::abs(at(2) - 500) <= 2);
    CHECK(std::abs(at(3) - 200) <= 2);
    CHECK_EQ(e.macro(Macro::Density), 500);         // where it is set does not move
    CHECK_EQ(e.macroLive(Macro::Space), 500);       // the others are not modulated
}

TEST_CASE("macro modulation: the result is clamped, the hand moves the centre, and a command changes or ends it") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(scene(R"({ "tension": { "value": 0.9, "lfo": { "shape": "square", "period": "1 bar", "depth": 1 } } })")), &err));
    static OutBuffer o; o.clear();
    CHECK_EQ(e.macroLive(Macro::Tension, bars(0.25)), 1000);   // 0.9 + 0.5, clamped
    CHECK_EQ(e.macroLive(Macro::Tension, bars(0.75)), 400);
    e.apply(cmdSetMacro(Macro::Tension, 0.3), o);
    CHECK_EQ(e.macroLive(Macro::Tension, bars(0.25)), 800);
    CHECK_EQ(e.macroLive(Macro::Tension, bars(0.75)), 0);
    e.apply(cmdMacroMod(-1, ModShape::Triangle, 2 * bar, -0.4), o);   // every macro
    for (int k = 0; k < kMacroCount; ++k) {
        CHECK_EQ(e.macroMod(static_cast<Macro>(k)).shape, ModShape::Triangle);
        CHECK_EQ(e.macroMod(static_cast<Macro>(k)).depthPermille, -400);
    }
    CHECK_EQ(e.macroLive(Macro::Memory, 0), 500 + 200);         // a triangle starts at −1; depth −0.4: +0.2
    e.apply(cmdMacroMod(static_cast<int>(Macro::Memory), ModShape::Sine, 0, 0.5), o);   // period 0: off
    CHECK(!e.macroMod(Macro::Memory).active());
    CHECK_EQ(e.macroLive(Macro::Memory, bars(0.3)), 500);
    CHECK(e.macroMod(Macro::Space).active());
    e.apply(cmdMacroMod(-1, ModShape::Sine, bar, 0), o);       // depth 0: every one off
    for (int k = 0; k < kMacroCount; ++k) CHECK(!e.macroMod(static_cast<Macro>(k)).active());
}

TEST_CASE("macro modulation: the music hears it, random shapes repeat with the seed, and it survives save and load") {
    std::string err;
    const std::string text = scene(R"({ "density": { "lfo": { "shape": "random", "period": "1/2", "depth": 1 } },
                                         "space": { "lfo": { "shape": "smooth", "period": "3 bars", "depth": -0.7 } } })");
    Engine a, b, plain;
    REQUIRE(a.prepare(parse(text), &err));
    REQUIRE(b.prepare(parse(text), &err));
    REQUIRE(plain.prepare(parse(scene("{}")), &err));
    const auto ea = renderTo(a, bars(4)), eb = renderTo(b, bars(4)), ep = renderTo(plain, bars(4));
    CHECK_EQ(ea.size(), eb.size());
    CHECK(ea.size() != ep.size());                  // density moving changes how many notes there are
    int lo = 1000, hi = 0;
    for (double x = 0; x < 8; x += 0.5) { const int v = a.macroLive(Macro::Density, bars(x)); lo = std::min(lo, v); hi = std::max(hi, v); }
    CHECK(hi - lo > 300);
    // the state carries a modulator set live
    static OutBuffer o; o.clear();
    a.apply(cmdMacroMod(static_cast<int>(Macro::Motion), ModShape::RampDown, 3 * kQuarter, 0.25), o);
    const Json st = saveRuntimeState(a);
    Engine c; REQUIRE(c.prepare(parse(text), &err));
    REQUIRE(loadRuntimeState(c, st, &err));
    CHECK_EQ(c.macroMod(Macro::Motion).shape, ModShape::RampDown);
    CHECK_EQ(c.macroMod(Macro::Motion).period, 3 * kQuarter);
    CHECK_EQ(c.macroMod(Macro::Motion).depthPermille, 250);
    CHECK_EQ(c.macroLive(Macro::Space, bars(5.5)), a.macroLive(Macro::Space, bars(5.5)));
}

TEST_CASE("macro modulation: bad lfo blocks are refused; a performance event sets one") {
    std::string why;
    parse(scene(R"({ "density": { "lfo": { "shape": "envelope" } } })"), &why);
    CHECK(why.find("shape") != std::string::npos);
    why.clear(); parse(scene(R"({ "density": { "lfo": { "depth": 2 } } })"), &why);
    CHECK(why.find("depth") != std::string::npos);
    why.clear(); parse(scene(R"({ "density": { "lfo": { "period": "1/32" } } })"), &why);
    CHECK(why.find("period") != std::string::npos);
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(scene("{}")), &err));
    Json j; REQUIRE(Json::parse(R"([{ "at": "1 bar", "do": "macroLfo", "macro": "all", "shape": "triangle", "period": "2 bars", "depth": 0.5 }])", j, &err));
    std::vector<TimedCommand> cmds;
    REQUIRE(parsePerformance(j, e, cmds, &err));
    REQUIRE(cmds.size() == 1u);
    static OutBuffer o; o.clear();
    e.apply(cmds[0].cmd, o);
    CHECK_EQ(e.macroMod(Macro::Resolution).period, 2 * bar);
    CHECK_EQ(e.macroMod(Macro::Resolution).depthPermille, 500);
}

TEST_CASE("macro modulation: through the C API and the snapshot") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_json(h, scene("{}").c_str(), err, 256) == 1);
    CHECK_EQ(gs_host_macro_lfo(h, 1, 0, 4.0, 0.5), 1);
    CHECK_EQ(gs_host_macro_lfo(h, 9, 0, 4.0, 0.5), 0);
    CHECK_EQ(gs_host_macro_lfo(h, 1, 7, 4.0, 0.5), 0);   // no envelope
    gs_host_play(h);
    auto sink = [](void*, const gs_midi*, int) {};
    for (uint64_t ns = 1'000'000; ns < 600'000'000; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr);
    gs_snapshot s{};
    REQUIRE(gs_host_snapshot(h, &s) == 1);
    CHECK_EQ(s.lfo_depth[1], 500);
    CHECK(std::abs(s.lfo_beats[1] - 4.0) < 1e-9);
    CHECK_EQ(s.lfo_shape[1], 0);
    CHECK_EQ(s.lfo_depth[2], 0);
    CHECK_EQ(s.macros[1], 500);
    CHECK(s.macros_live[1] > 500);                  // about a beat in: the sine is rising
    CHECK_EQ(s.macros_live[2], 500);
    gs_host_destroy(h);
}

TEST_CASE("host: play keeps the knobs and modulators the hand set; loading a scene forgets them") {
    gs_host* h = gs_host_create();
    char err[256];
    auto sink = [](void*, const gs_midi*, int) {};
    uint64_t ns = 1'000'000;
    auto run = [&](int periods) { for (int i = 0; i < periods; ++i, ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    auto snap = [&] { gs_snapshot s{}; run(10); gs_host_snapshot(h, &s); return s; };
    REQUIRE(gs_host_load_json(h, scene(R"({ "space": { "value": 0.2 } })").c_str(), err, 256) == 1);
    run(2);
    gs_host_set_macro(h, 1, 0.8);                    // while stopped
    gs_host_macro_lfo(h, -1, 6, 8.0, 0.3);
    gs_host_play(h); run(100);
    gs_snapshot s = snap();
    CHECK_EQ(s.macros[1], 800);
    CHECK_EQ(s.macros[5], 200);                      // the scene's, untouched
    CHECK_EQ(s.lfo_depth[4], 300);
    gs_host_set_macro(h, 5, 0.6);
    gs_host_stop(h); run(5);
    gs_host_play(h); run(5);
    s = snap();
    CHECK_EQ(s.macros[1], 800);
    CHECK_EQ(s.macros[5], 600);
    CHECK_EQ(s.lfo_shape[8], 6);
    gs_host_stop(h); run(5);
    REQUIRE(gs_host_load_json(h, scene(R"({ "space": { "value": 0.2 } })").c_str(), err, 256) == 1);
    gs_host_play(h); run(5);
    s = snap();
    CHECK_EQ(s.macros[1], 500);
    CHECK_EQ(s.macros[5], 200);
    CHECK_EQ(s.lfo_depth[4], 0);
    gs_host_destroy(h);
}

TEST_CASE("host: the snapshot logs notes as they sound, and reports form targets, lane ranges and live controls") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, (std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json").c_str(), err, 256) == 1);
    auto sink = [](void*, const gs_midi*, int) {};
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    gs_host_set_gravity(h, 0.4);
    gs_host_set_harmony_rate(h, 2.0);
    gs_host_set_tension_budget(h, -2);
    gs_host_play(h);
    run(3.0);
    gs_snapshot s{};
    REQUIRE(gs_host_snapshot(h, &s) == 1);
    CHECK(s.note_log_end > 0u);
    const gs_note_event& last = s.note_log[(s.note_log_end - 1) % GS_NOTE_LOG];
    CHECK_EQ(last.seq, s.note_log_end);
    CHECK(last.beats <= s.position_beats + 1e-6);
    CHECK(last.beats >= 0);                          // the opening is pad and bass alone: long notes
    CHECK(s.position_beats > 3.0 && s.position_beats < 5.0);   // 88 BPM, three seconds
    CHECK_EQ(s.gravity, 400);
    CHECK_EQ(s.harmony_rate, 2000);
    CHECK_EQ(s.tension_budget, -1);
    CHECK_EQ(s.form_section, 0);
    CHECK_EQ(s.form_target[5], -1);                  // the opening sets space at once (ramp 0): arrived
    gs_host_auto_lane(h, -1, 2);
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

TEST_CASE("engine: a recorded lane reports its range; the form reports where it is taking a macro") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(std::string(R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major",
        "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8" } ],
        "automation": [ { "macro": "tension", "bars": 2, "points": [[0, 0.2], [1, 0.9]] } ],
        "form": { "sections": [ { "name": "A", "bars": 4, "macros": { "density": 0.8 } } ] } })")), &err));
    renderTo(e, bars(1));
    CHECK_EQ(e.automation(Macro::Tension).lo, 200);
    CHECK_EQ(e.automation(Macro::Tension).hi, 900);
    CHECK_EQ(e.formTarget(Macro::Density), 800);
    CHECK_EQ(e.formTarget(Macro::Space), -1);
    static OutBuffer o; o.clear();
    e.apply(cmdSetMacro(Macro::Density, 0.3), o);    // the hand takes it from the form
    CHECK_EQ(e.formTarget(Macro::Density), -1);
}

TEST_CASE("host: key and harmony from the interface; the key and live controls stay when play starts again") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, (std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json").c_str(), err, 256) == 1);
    auto sink = [](void*, const gs_midi*, int) {};
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    auto snap = [&] { gs_snapshot s{}; run(0.05); gs_host_snapshot(h, &s); return s; };
    const int lydian = [] { for (int i = 0; i < gs_scale_count(); ++i) if (std::string(gs_scale_name(i)) == "Lydian") return i; return -1; }();
    REQUIRE(lydian >= 0);
    CHECK(gs_scale_category(lydian) >= 0);
    for (int i = 0; i < gs_scale_count(); ++i)
        if (std::string(gs_scale_name(i)) == "Aeolian") { CHECK_EQ(gs_scale_category(i), -1); CHECK(std::string(gs_scale_name(gs_scale_canonical(i))) == "Natural minor"); }
    gs_host_play(h); run(1.0);
    gs_snapshot s = snap();
    const int tonic = s.scene_tonic, scale = s.scene_scale;
    CHECK_EQ(s.tonic, tonic);
    CHECK_EQ(s.scale, scale);
    REQUIRE(gs_host_set_key(h, 7, lydian, 0) == 1);  // G lydian, now
    gs_host_set_gravity(h, 0.3);
    s = snap();
    CHECK_EQ(s.tonic, 7);
    CHECK_EQ(s.scale, lydian);
    CHECK_EQ(s.scene_tonic, tonic);
    CHECK(gs_host_set_key(h, 0, gs_scale_count(), 0) == 0);
    CHECK(gs_host_harmony_select(h, "nonsense", 0) == 0);
    CHECK(gs_host_harmony_select(h, "IV", 0) == 1);
    REQUIRE(gs_host_harmony(h, 1, 0) == 1);          // hold
    s = snap();
    CHECK_EQ(s.harmony_hold, 1);
    gs_host_harmony(h, 2, 0);                        // resume
    s = snap();
    CHECK_EQ(s.harmony_hold, 0);
    gs_host_stop(h); run(0.1);
    gs_host_play(h); run(0.5);
    s = snap();
    CHECK_EQ(s.tonic, 7);                            // kept
    CHECK_EQ(s.scale, lydian);
    CHECK_EQ(s.gravity, 300);
    gs_host_set_key(h, -1, -1, 0);                   // back to the scene's
    s = snap();
    CHECK_EQ(s.tonic, tonic);
    CHECK_EQ(s.scale, scale);
    gs_host_stop(h); run(0.1);
    REQUIRE(gs_host_load_file(h, (std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json").c_str(), err, 256) == 1);
    gs_host_set_key(h, 2, lydian, 0);
    gs_host_stop(h); run(0.1);
    REQUIRE(gs_host_load_file(h, (std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json").c_str(), err, 256) == 1);
    gs_host_play(h); run(0.5);
    s = snap();
    CHECK_EQ(s.tonic, tonic);                        // a new load forgets it
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

TEST_CASE("host: a voice, live: performance values, pattern, locks, following, take, Turing and Euclid") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.8 } },
        { "id": "t", "engine": "turing", "channel": 2, "step": "1/8" },
        { "id": "e", "engine": "euclidean", "channel": 3, "step": "1/16", "euclid": { "steps": 16, "pulses": 5 } } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    static int notesA = 0;
    auto sink = [](void*, const gs_midi* ev, int n) { for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && (ev[i].bytes[0] & 15) == 0 && ev[i].bytes[2] > 0) ++notesA; };
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    auto snap = [&] { gs_snapshot s{}; run(0.05); gs_host_snapshot(h, &s); return s; };
    gs_host_play(h); run(2.0);
    gs_snapshot s = snap();
    CHECK(std::string(gs_engine_name(s.voices[0].engine)) == "steps");
    CHECK(std::string(gs_engine_name(s.voices[1].engine)) == "turing");
    CHECK_EQ(s.voices[0].density, 1000);
    CHECK_EQ(s.voices[2].euclid_pulses, 5);
    CHECK_EQ(s.voices[2].euclid_steps, 16);
    CHECK(notesA > 0);
    REQUIRE(gs_host_voice_set(h, 0, 0, 0) == 1);     // density 0: the voice falls silent
    gs_host_voice_set(h, 0, 1, 2);                   // two octaves up
    CHECK(gs_host_voice_set(h, 0, 9, 1) == 0);
    s = snap();
    CHECK_EQ(s.voices[0].density, 0);
    CHECK_EQ(s.voices[0].octave, 2);
    notesA = 0; run(2.0);
    CHECK_EQ(notesA, 0);
    gs_host_voice_set(h, 0, 0, 1000);
    gs_host_voice_lock(h, 0, 0, 1);
    gs_host_voice_follow(h, 0, 3);
    s = snap();
    CHECK_EQ(s.voices[0].locks, 1);
    CHECK_EQ(s.voices[0].follow, 3);
    gs_host_voice_turing(h, 1, 0, -400);
    gs_host_voice_pulses(h, 2, 9);
    run(2.5);                                        // the Euclid voice takes it at its next cycle
    s = snap();
    CHECK_EQ(s.voices[1].turing_knob, -400);
    CHECK_EQ(s.voices[2].euclid_pulses, 9);
    gs_host_voice_take(h, 0, 1);                     // loop its last bar
    run(2.5);
    s = snap();
    CHECK_EQ(s.voices[0].take, 2);
    gs_host_voice_take(h, 0, 0);
    s = snap();
    CHECK_EQ(s.voices[0].take, 1);                   // released, still kept
    gs_host_voice_lock(h, 0, 0, 0);
    gs_host_voice_pattern(h, 0, 0);                  // mutate
    run(1.0);
    s = snap();
    const int undo = s.voices[0].undo;
    gs_host_voice_pattern(h, 0, 1);
    s = snap();
    CHECK(s.voices[0].undo <= undo);
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

TEST_CASE("save as: a scene rewritten with what was set live loads with those settings") {
    char err[256];
    const std::string path = std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json";
    char* src = gs_scene_resolve_file(path.c_str(), err, 256);
    REQUIRE(src != nullptr);
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, src, err, 256) == 1);
    auto sink = [](void*, const gs_midi*, int) {};
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    auto snap = [&] { gs_snapshot s{}; run(0.05); gs_host_snapshot(h, &s); return s; };
    int lydian = -1;
    for (int i = 0; i < gs_scale_count(); ++i) if (std::string(gs_scale_name(i)) == "Lydian") lydian = i;
    gs_host_play(h); run(0.5);
    gs_host_set_key(h, 3, lydian, 0);
    gs_host_set_tempo(h, 101);
    gs_host_set_macro(h, 6, 0.8);
    gs_host_macro_lfo(h, 2, 1, 6.0, -0.4);
    gs_host_set_gravity(h, 0.35);
    gs_host_set_chromaticism(h, 0.2);
    gs_host_voice_set(h, 0, 1, -1);                  // an octave down
    gs_host_voice_set(h, 0, 2, 10);                  // louder
    gs_host_voice_set(h, 1, 3, 1500);                // longer notes
    gs_host_voice_follow(h, 2, 3);
    gs_host_mute(h, 3, 1);
    run(0.5);
    const gs_snapshot a = snap();
    char* saved = gs_scene_with_live(src, &a, "An Arc, mine", err, 256);
    if (!saved) std::printf("  %s\n", err);
    REQUIRE(saved != nullptr);
    gs_host_stop(h); run(0.1);

    Json j; REQUIRE(Json::parse(saved, j));
    CHECK(j.get("name")->asString() == "An Arc, mine");
    CHECK(j.get("form") != nullptr);                 // what was not set live stays
    REQUIRE(gs_host_load_json(h, saved, err, 256) == 1);
    gs_host_play(h); run(0.3);
    const gs_snapshot b = snap();
    CHECK_EQ(b.tonic, 3);
    CHECK_EQ(b.scale, lydian);
    CHECK(std::abs(b.bpm - 101) < 1e-6);
    CHECK_EQ(b.macros[6], a.macros[6]);
    CHECK_EQ(b.lfo_shape[2], 1);
    CHECK_EQ(b.lfo_depth[2], -400);
    CHECK(std::abs(b.lfo_beats[2] - 6.0) < 1e-6);
    CHECK_EQ(b.gravity, 350);
    CHECK_EQ(b.chromaticism, 200);
    CHECK_EQ(b.voices[0].octave, -1);
    CHECK_EQ(b.voices[2].follow, 3);
    CHECK_EQ(b.voices[3].muted, 1);
    CHECK_EQ(b.voices[1].length, 1000);              // the scale went into the written gate
    gs_host_stop(h); run(0.1);
    gs_free(saved);
    gs_free(src);
    gs_host_destroy(h);
}

TEST_CASE("scene files: a member replaced, added or removed, and checked") {
    char err[256];
    const char* src = R"({ "name": "x", "tempo": 90, "voices": [ { "id": "a", "engine": "steps", "channel": 1 } ] })";
    char* a = gs_scene_with_member(src, "form", R"({ "end": "hold", "sections": [ { "name": "A", "bars": 4, "mute": "a" }, { "bars": 2, "unmute": ["a"] } ] })", err, 256);
    REQUIRE(a != nullptr);
    Json j; REQUIRE(Json::parse(a, j));
    CHECK_EQ(j.get("form")->get("sections")->size(), 2u);
    char* b = gs_scene_with_member(a, "tempo", "120", err, 256);
    REQUIRE(b != nullptr);
    REQUIRE(Json::parse(b, j));
    CHECK(j.members()[1].first == "tempo");   // in its place
    char* c = gs_scene_with_member(b, "form", nullptr, err, 256);
    REQUIRE(c != nullptr);
    REQUIRE(Json::parse(c, j));
    CHECK(j.get("form") == nullptr);
    CHECK(gs_scene_with_member(src, "form", R"({ "sections": [ { "bars": 0 } ] })", err, 256) == nullptr);
    CHECK(std::string(err).size() > 0);
    gs_free(a); gs_free(b); gs_free(c);
}

TEST_CASE("scene files: a voice added from another scene with what it follows, removed, and a new scene") {
    char err[256];
    char* tint = gs_scene_resolve_file((std::string(GENSEQ_SOURCE_DIR) + "/presets/tintinnabuli_duet.json").c_str(), err, 256);
    REQUIRE(tint != nullptr);
    Json t; REQUIRE(Json::parse(tint, t));
    std::string follower;                            // a voice that names another
    for (const auto& v : t.get("voices")->items()) if (std::string(v.dump()).find("\"source\"") != std::string::npos) follower = v.get("id")->asString();
    REQUIRE(!follower.empty());
    char* n = gs_scene_new("Mine", 72, 2, 0, 3, 4, tint, follower.c_str(), err, 256);
    if (!n) std::printf("  %s\n", err);
    REQUIRE(n != nullptr);
    Json j; REQUIRE(Json::parse(n, j));
    CHECK_EQ(j.get("voices")->size(), 2u);           // and its source
    CHECK_EQ(j.get("beatsPerBar")->asInt(), 3);
    char* m = gs_scene_add_voice(n, tint, follower.c_str(), err, 256);
    REQUIRE(m != nullptr);
    REQUIRE(Json::parse(m, j));
    CHECK_EQ(j.get("voices")->size(), 4u);           // renamed copies
    gs_host* h = gs_host_create();
    CHECK(gs_host_load_json(h, m, err, 256) == 1);
    gs_host_destroy(h);
    const std::string src = j.get("voices")->items()[0].get("id")->asString();
    CHECK(gs_scene_remove_voice(n, src.c_str(), err, 256) == nullptr);   // the follower names it
    char* r = gs_scene_remove_voice(n, follower.c_str(), err, 256);
    REQUIRE(r != nullptr);
    REQUIRE(Json::parse(r, j));
    CHECK_EQ(j.get("voices")->size(), 1u);
    CHECK(gs_scene_remove_voice(r, src.c_str(), err, 256) == nullptr);   // the last one stays
    gs_free(tint); gs_free(n); gs_free(m); gs_free(r);
}

TEST_CASE("host: what was set on a voice's page stays through stop and play, and goes with a new scene") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16" },
        { "id": "t", "engine": "turing", "channel": 2, "step": "1/8" },
        { "id": "e", "engine": "euclidean", "channel": 3, "step": "1/16", "euclid": { "steps": 16, "pulses": 5 } } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    auto snap = [&] { gs_snapshot s{}; run(0.05); gs_host_snapshot(h, &s); return s; };
    gs_host_play(h); run(0.5);
    gs_host_voice_set(h, 0, 0, 600); gs_host_voice_set(h, 0, 1, -1); gs_host_voice_set(h, 0, 4, 600);
    gs_host_voice_follow(h, 0, 3);
    gs_host_mute(h, 1, 1);
    gs_host_voice_turing(h, 1, 0, -300);
    gs_host_voice_pulses(h, 2, 7);
    run(0.5);
    gs_host_stop(h); run(0.2);
    gs_host_play(h); run(0.2);
    gs_snapshot s = snap();
    CHECK_EQ(s.voices[0].density, 600);
    CHECK_EQ(s.voices[0].octave, -1);
    CHECK_EQ(s.voices[0].swing, 600);
    CHECK_EQ(s.voices[0].follow, 3);
    CHECK(s.voices[1].muted != 0);
    CHECK_EQ(s.voices[1].turing_knob, -300);
    run(2.5);
    s = snap();
    CHECK_EQ(s.voices[2].euclid_pulses, 7);
    gs_host_stop(h); run(0.2);
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);   // another scene: as written
    gs_host_play(h); run(0.2);
    s = snap();
    CHECK_EQ(s.voices[0].density, 1000);
    CHECK(s.voices[1].muted == 0);
    gs_host_destroy(h);
}

TEST_CASE("save as: the harmony rate set live is written, and a scene's rate is where the live rate starts") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major",
        "harmony": { "mode": "fifths", "rhythm": "2 bars" },
        "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8" } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    gs_host_play(h); run(0.3);
    gs_host_set_harmony_rate(h, 2.0);
    run(0.3);
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    CHECK_EQ(s.harmony_rate, 2000);
    char* saved = gs_scene_with_live(json, &s, "Faster", err, 256);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    CHECK(j.get("harmony")->get("rate")->asDouble() == 2.0);
    gs_host_stop(h); run(0.1);
    gs_host* h2 = gs_host_create();
    REQUIRE(gs_host_load_json(h2, saved, err, 256) == 1);
    gs_host_play(h2);
    for (uint64_t t = 1'000'000; t < 300'000'000; t += 2'000'000) gs_host_process(h2, t, nullptr, nullptr);
    gs_snapshot s2{}; gs_host_snapshot(h2, &s2);
    CHECK_EQ(s2.harmony_rate, 2000);
    gs_free(saved);
    gs_host_destroy(h); gs_host_destroy(h2);
}

TEST_CASE("scene files: a voice brought into another key moves with it, its triad taking the new third") {
    char err[256];
    char* tint = gs_scene_resolve_file((std::string(GENSEQ_SOURCE_DIR) + "/presets/tintinnabuli_duet.json").c_str(), err, 256);
    REQUIRE(tint != nullptr);                          // A aeolian: M-voice register A3, range C4–A5; T-voice A minor
    const int major = genseq::ScaleLibrary::builtin().indexOf("major");
    char* n = gs_scene_new("In C", 60, 0, major, 4, 4, tint, "t", err, 256);
    if (!n) std::printf("  %s\n", err);
    REQUIRE(n != nullptr);
    Json j; REQUIRE(Json::parse(n, j));
    const Json* m = nullptr; const Json* t = nullptr;
    for (const auto& v : j.get("voices")->items()) (v.get("id")->asString() == "m" ? m : t) = &v;
    REQUIRE(m != nullptr); REQUIRE(t != nullptr);
    CHECK(m->get("register")->asString() == "C4");    // up a minor third, the nearest way
    CHECK((*m->get("range"))[0].asString() == "Eb4");
    CHECK((*m->get("range"))[1].asString() == "C6");
    CHECK(t->get("tintinnabuli")->get("triadTonic")->asString() == "C");
    CHECK(t->get("tintinnabuli")->get("triad")->asString() == "major");
    gs_host* h = gs_host_create();
    CHECK(gs_host_load_json(h, n, err, 256) == 1);
    gs_host_destroy(h);
    char* same = gs_scene_add_voice(tint, tint, "t", err, 256);   // the same key: as it was
    REQUIRE(same != nullptr);
    REQUIRE(Json::parse(same, j));
    int minorT = 0;
    for (const auto& v : j.get("voices")->items())
        if (const Json* tt = v.get("tintinnabuli")) minorT += tt->get("triad")->asString() == "minor";
    CHECK_EQ(minorT, 2);
    gs_free(tint); gs_free(n); gs_free(same);
}

TEST_CASE("scene files: a voice's definition read, one member set, all of it replaced, and checked") {
    char err[256];
    const char* json = R"({ "tempo": 100, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "register": "C4" },
        { "id": "b", "engine": "steps", "channel": 2 } ] })";
    char* v = gs_scene_voice(json, "a");
    REQUIRE(v != nullptr);
    Json j; REQUIRE(Json::parse(v, j));
    CHECK(j.get("register")->asString() == "C4");
    CHECK(gs_scene_voice(json, "zz") == nullptr);
    char* s1 = gs_scene_with_voice(json, "a", "register", "\"G3\"", err, 256);
    REQUIRE(s1 != nullptr);
    REQUIRE(Json::parse(s1, j));
    CHECK(j.get("voices")->items()[0].get("register")->asString() == "G3");
    CHECK(gs_scene_with_voice(json, "a", "channel", "40", err, 256) == nullptr);   // checked
    char* s2 = gs_scene_with_voice(json, "b", nullptr, R"({ "id": "b", "engine": "turing", "channel": 5 })", err, 256);
    REQUIRE(s2 != nullptr);
    REQUIRE(Json::parse(s2, j));
    CHECK(j.get("voices")->items()[1].get("engine")->asString() == "turing");
    char* s3 = gs_scene_with_voice(json, "a", "register", nullptr, err, 256);
    REQUIRE(s3 != nullptr);
    REQUIRE(Json::parse(s3, j));
    CHECK(j.get("voices")->items()[0].get("register") == nullptr);
    gs_free(v); gs_free(s1); gs_free(s2); gs_free(s3);
}

TEST_CASE("save as: a mutated pattern is written out and plays again as it was; an untouched one is left to the seed") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 11, "tempo": 120, "tonic": "D", "scale": "dorian", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.7 } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/8" } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](gs_host* x, double seconds) { for (uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 2'000'000) gs_host_process(x, ns, nullptr, nullptr); };
    gs_host_play(h); run(h, 0.5);
    for (int k = 0; k < 4; ++k) { gs_host_voice_pattern(h, 0, 0); run(h, 0.1); }   // mutate a few times
    char* saved = gs_host_scene_with_live(h, json, "Mutated", err, 256);
    if (!saved) std::printf("  %s\n", err);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    const Json& a = j.get("voices")->items()[0];
    const Json& b = j.get("voices")->items()[1];
    REQUIRE(a.get("pattern") != nullptr);
    CHECK(a.get("pattern")->get("pitch") != nullptr);
    CHECK(a.get("pattern")->get("rhythm") != nullptr);
    CHECK(b.get("pattern") == nullptr);
    {   // what is written comes back exactly: the mutated pattern's pitch, rhythm, velocity and gate
        SceneConfig sc; std::string why;
        REQUIRE(parseScene(j, sc, &why));
        auto* e = new genseq::Engine;
        REQUIRE(e->prepare(sc, &why));
        e->start();
        const genseq::Pattern& p = e->voice(0).mem.current();
        Json written = withPattern(a, p, genseq::EngineType::Steps);
        CHECK(written.get("pattern")->dump() == a.get("pattern")->dump());
        delete e;
    }
    // the saved scene's first pattern is the mutated one
    gs_host* h2 = gs_host_create();
    REQUIRE(gs_host_load_json(h2, saved, err, 256) == 1);
    uint64_t ns2 = 1'000'000;
    gs_host_play(h2);
    for (; ns2 < 200'000'000; ns2 += 2'000'000) gs_host_process(h2, ns2, nullptr, nullptr);
    char* again = gs_host_scene_with_live(h2, saved, "Again", err, 256);   // unchanged since it loaded: nothing new written
    REQUIRE(again != nullptr);
    Json j2; REQUIRE(Json::parse(again, j2));
    CHECK(j2.get("voices")->items()[0].get("pattern")->dump() == a.get("pattern")->dump());
    // undone back to the original: nothing written
    for (int k = 0; k < 4; ++k) { gs_host_voice_pattern(h, 0, 1); run(h, 0.05); }
    gs_host_voice_pattern(h, 0, 2); run(h, 0.1);
    char* back = gs_host_scene_with_live(h, json, "Back", err, 256);
    REQUIRE(back != nullptr);
    REQUIRE(Json::parse(back, j));
    CHECK(j.get("voices")->items()[0].get("pattern") == nullptr);
    gs_free(saved); gs_free(again); gs_free(back);
    gs_host_destroy(h); gs_host_destroy(h2);
}

TEST_CASE("save as: a Turing register, a cellular generation and what a Markov chain learned are written, and start again there") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 5, "tempo": 160, "tonic": "C", "scale": "major", "voices": [
        { "id": "src", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 0.9 } },
        { "id": "tm", "engine": "turing", "channel": 2, "step": "1/16", "turing": { "knob": 0.2 } },
        { "id": "ca", "engine": "cellular", "channel": 3, "step": "1/16", "cellular": { "rule": 30, "width": 16, "start": "centre" } },
        { "id": "mk", "engine": "markov", "channel": 4, "step": "1/8", "markov": { "from": "src", "order": 1 } },
        { "id": "still", "engine": "turing", "channel": 5, "turing": { "knob": 1 } } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    uint64_t ns = 1'000'000;
    gs_host_play(h);
    for (uint64_t end = ns + 6'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr);
    char* saved = gs_host_scene_with_live(h, json, "Grown", err, 256);
    if (!saved) std::printf("  %s\n", err);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    const auto& vs = j.get("voices")->items();
    REQUIRE(vs[1].get("turing")->get("initial") != nullptr);
    REQUIRE(vs[2].get("cellular")->get("start") != nullptr);
    CHECK(vs[2].get("cellular")->get("start")->asString().size() == 16u);
    REQUIRE(vs[3].get("markov")->get("model") != nullptr);
    CHECK(vs[3].get("markov")->get("model")->get("learned")->asInt() > 0);
    CHECK(vs[4].get("turing")->get("initial") == nullptr);     // locked: as the seed made it
    // loaded again, each starts where it was
    SceneConfig sc; std::string why;
    REQUIRE(parseScene(j, sc, &why));
    auto* e = new Engine;
    REQUIRE(e->prepare(sc, &why));
    e->start();
    const uint64_t reg = std::strtoull(vs[1].get("turing")->get("initial")->asString().c_str(), nullptr, 16);
    CHECK(e->voice(1).reg == reg);
    std::string row;
    for (int i = 0; i < 16; ++i) row += (e->voice(2).caRows[0] >> i) & 1ull ? 'x' : '.';
    CHECK(row == vs[2].get("cellular")->get("start")->asString());
    CHECK_EQ(static_cast<int64_t>(e->voice(3).mk.learned), vs[3].get("markov")->get("model")->get("learned")->asInt());
    {   // the tables, row for row
        const Json& pt = *vs[3].get("markov")->get("model")->get("pitch");
        REQUIRE(e->voice(3).mk.pitch.rows.size() == pt.size());
        for (std::size_t r = 0; r < pt.size(); ++r) {
            const auto& row = e->voice(3).mk.pitch.rows[r];
            CHECK_EQ(static_cast<int64_t>(row.ctx), pt[r][0].asInt());
            uint32_t total = 0;
            for (const auto& c : pt[r][1].items()) { CHECK_EQ(static_cast<int64_t>(row.n[static_cast<std::size_t>(c[0].asInt())]), c[1].asInt()); total += static_cast<uint32_t>(c[1].asInt()); }
            CHECK_EQ(row.total, total);
        }
    }
    delete e;
    gs_free(saved);
    gs_host_destroy(h);
}

TEST_CASE("scene files: a degree moved off the scale is written \"3#\" and read back with its alteration") {
    const char* json = R"({ "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "pattern": { "pitch": [0, "3#", "6b", "-1bb", 2], "rhythm": "xxxxx" } } ] })";
    Json j; REQUIRE(Json::parse(json, j));
    SceneConfig sc; std::string why;
    REQUIRE(parseScene(j, sc, &why));
    auto* e = new Engine;
    REQUIRE(e->prepare(sc, &why));
    e->start();
    const Pattern& p = e->voice(0).mem.current();
    CHECK_EQ(p.pitch.at(1).notes[0].degree, 3); CHECK_EQ(p.pitch.at(1).notes[0].alteration, 1);
    CHECK_EQ(p.pitch.at(2).notes[0].alteration, -1);
    CHECK_EQ(p.pitch.at(3).notes[0].degree, -1); CHECK_EQ(p.pitch.at(3).notes[0].alteration, -2);
    const Json w = withPattern(j.get("voices")->items()[0], p, EngineType::Steps);
    CHECK(w.get("pattern")->get("pitch")->dump() == j.get("voices")->items()[0].get("pattern")->get("pitch")->dump());
    delete e;
    Json bad; REQUIRE(Json::parse(R"({ "voices": [ { "id": "a", "pattern": { "pitch": ["3x"] } } ] })", bad));
    CHECK(!parseScene(bad, sc, &why));
}

TEST_CASE("scene files: a rhythm step can be several steps long (\"x*3\"), plays so and is written back so") {
    const char* json = R"({ "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 1 }, "humanize": { "timing": 0 },
          "pattern": { "pitch": [0, 2], "rhythm": "x*3.x*2-*2 3" } } ] })";
    Json j; REQUIRE(Json::parse(json, j));
    SceneConfig sc; std::string why;
    REQUIRE(parseScene(j, sc, &why));
    auto* e = new Engine;
    REQUIRE(e->prepare(sc, &why));
    e->start();
    const Pattern& p = e->voice(0).mem.current();
    REQUIRE(p.rhythm.length == 5);
    CHECK_EQ(p.rhythm.at(0).duration, 3);
    CHECK_EQ(p.rhythm.at(1).duration, 1);
    CHECK_EQ(p.rhythm.at(3).duration, 2);
    const MusicalTime st = noteValue(1, 16);
    std::vector<MusicalTime> ons;
    for (const auto& ev : renderTo(*e, 8 * st)) if ((ev.status & 0xF0) == 0x90 && ev.d2 > 0) ons.push_back(ev.time);
    REQUIRE(ons.size() >= 2);
    CHECK_EQ(ons[1] - ons[0], 4 * st);                  // three steps of note, one of rest
    const Json w = withPattern(j.get("voices")->items()[0], p, EngineType::Steps);
    CHECK(w.get("pattern")->get("rhythm")->asString() == "x*3.x*2-*2 3");
    delete e;
    Json bad; REQUIRE(Json::parse(R"({ "voices": [ { "id": "a", "pattern": { "rhythm": "x*0" } } ] })", bad));
    CHECK(!parseScene(bad, sc, &why));
}

TEST_CASE("save: a take playing in a voice's place is written as its take, and plays again from the file; released, it is gone") {
    const char* base = R"({ "seed": 4, "tempo": 120, "tonic": "C", "scale": "major",
        "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 0.7 } } ] })";
    auto sink = [](void*, const gs_midi*, int) {};
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, base, err, 256) == 1);
    gs_host_play(h);
    uint64_t ns = 1'000'000;
    auto run = [&](gs_host* x, double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(x, ns, sink, nullptr); };
    run(h, 4.5);
    REQUIRE(gs_host_voice_take(h, 0, 2) == 1);
    run(h, 2.0);
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    REQUIRE(s.voices[0].take == 2);
    char* saved = gs_host_scene_with_live(h, base, "With take", err, 256);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    const Json* tk = j.get("voices")->items()[0].get("take");
    REQUIRE(tk != nullptr);
    CHECK_EQ(tk->get("bars")->asInt(), 2);
    CHECK(tk->get("notes")->size() > 2);
    gs_host* r = gs_host_create();
    REQUIRE(gs_host_load_json(r, saved, err, 256) == 1);
    gs_host_play(r); run(r, 0.5);
    gs_snapshot s2{}; gs_host_snapshot(r, &s2);
    CHECK_EQ(s2.voices[0].take, 2);                      // the file plays the take from the start
    {   // an edit while the take plays (the scene with it, a tempo-free change): it plays on
        char* live = gs_host_scene_with_live(r, saved, "Edited", err, 256);
        REQUIRE(live != nullptr);
        REQUIRE(gs_host_change_json(r, live, -1, err, 256) == 1);
        gs_free(live);
        run(r, 3.0);
        gs_snapshot s3{}; gs_host_snapshot(r, &s3);
        CHECK_EQ(s3.voices[0].take, 2);
        CHECK(s3.playing != 0);
    }
    const std::string withTake = saved;
    gs_free(saved);
    gs_host_voice_take(h, 0, 0); run(h, 2.0);           // released: saved without it
    char* again = gs_host_scene_with_live(h, withTake.c_str(), "No take", err, 256);   // from the file with it
    REQUIRE(again != nullptr);
    Json j2; REQUIRE(Json::parse(again, j2));
    CHECK(j2.get("voices")->items()[0].get("take") == nullptr);
    gs_free(again);
    gs_host_destroy(h); gs_host_destroy(r);
}

TEST_CASE("save: a motif that has drifted is written as it stands; the file starts from it") {
    const char* base = R"({ "seed": 3, "tempo": 240, "tonic": "C", "scale": "major",
      "voices": [ { "id": "m", "engine": "motif", "channel": 1, "step": "1/8", "register": "C5", "range": ["C4", "C6"],
                    "motif": { "notes": [0, 1, 2, 0], "durations": [1, 1, 2, 1], "silence": 1, "develop": 1, "drift": 1 } } ] })";
    auto sink = [](void*, const gs_midi*, int) {};
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, base, err, 256) == 1);
    gs_host_play(h);
    uint64_t ns = 1'000'000;
    for (uint64_t end = ns + 8'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr);
    char* saved = gs_host_scene_with_live(h, base, "Drifted", err, 256);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    const Json* mo = j.get("voices")->items()[0].get("motif");
    REQUIRE(mo != nullptr);
    CHECK(mo->get("develop") != nullptr);               // the other settings stay
    REQUIRE(mo->get("notes") != nullptr);
    Json orig; REQUIRE(Json::parse(base, orig));
    const std::string first = orig.get("voices")->items()[0].get("motif")->get("notes")->dump();
    CHECK(mo->get("notes")->dump() != first);           // not the motif first written
    CHECK(mo->get("notes")->size() == mo->get("durations")->size());
    SceneConfig sc; std::string why;
    CHECK(parseScene(j, sc, &why));
    gs_free(saved);
    gs_host_destroy(h);
}

TEST_CASE("MIDI clock out: Start, 24 clocks a quarter in time at each tempo, Stop") {
    const char* scene = R"({ "tempo": 120, "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8" } ] })";
    static std::vector<std::pair<uint8_t, uint64_t>> sys;
    auto sink = [](void*, const gs_midi* ev, int n) { for (int i = 0; i < n; ++i) if (ev[i].bytes[0] >= 0xF8 || ev[i].bytes[0] == 0xFA || ev[i].bytes[0] == 0xFC) sys.push_back({ev[i].bytes[0], ev[i].host_ns}); };
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double sec) { for (uint64_t end = ns + static_cast<uint64_t>(sec * 1e9); ns < end; ns += 1'000'000) gs_host_process(h, ns, sink, nullptr); };
    gs_host_play(h); run(1.0);
    CHECK(sys.empty());                                 // off by default
    gs_host_stop(h); run(0.1);
    gs_host_clock_out(h, 1);
    gs_host_play(h); run(2.0);
    REQUIRE(sys.size() > 10);
    CHECK_EQ(sys[0].first, 0xFA);
    CHECK_EQ(sys[1].first, 0xF8);
    CHECK(sys[1].second == sys[0].second);              // the first clock with Start
    std::size_t clocks = 0; bool even = true;
    for (std::size_t i = 2; i < sys.size(); ++i) {
        if (sys[i].first != 0xF8) continue;
        ++clocks;
        const int64_t d = static_cast<int64_t>(sys[i].second - sys[i - 1].second);
        if (d < 20'800'000 || d > 20'870'000) even = false;   // 60 s / 120 / 24 = 20.83 ms
    }
    CHECK(even);
    CHECK(clocks >= 80 && clocks <= 96);                // about 4 beats in 2 s, less the lookahead
    sys.clear();
    gs_host_set_tempo(h, 90); run(2.0);
    bool slower = true;
    for (std::size_t i = 6; i < sys.size(); ++i) {
        const int64_t d = static_cast<int64_t>(sys[i].second - sys[i - 1].second);
        if (d < 27'740'000 || d > 27'820'000) slower = false;   // 27.78 ms at 90
    }
    CHECK(sys.size() > 50 && slower);
    gs_host_stop(h); run(0.1);
    REQUIRE(!sys.empty());
    CHECK_EQ(sys.back().first, 0xFC);
    gs_host_destroy(h);
}

TEST_CASE("MIDI clock in: Start waits for the first clock, the notes follow the clocks' tempo and beat, Stop stops") {
    const char* scene = R"({ "tempo": 120, "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8",
        "steps": { "density": 1 }, "humanize": { "timing": 0 } } ] })";
    static std::vector<uint64_t> ons;
    auto sink = [](void*, const gs_midi* ev, int n) { for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) ons.push_back(ev[i].host_ns); };
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    uint64_t ns = 1'000'000;
    std::vector<uint64_t> clocks;
    uint64_t nextClock = 0, period = 0;
    const uint8_t F8 = 0xF8, FA = 0xFA, FC = 0xFC;
    auto run = [&](double sec) {
        for (uint64_t end = ns + static_cast<uint64_t>(sec * 1e9); ns < end; ns += 1'000'000) {
            if (period && ns >= nextClock) { gs_host_midi_in(h, nextClock, 0, &F8, 1); clocks.push_back(nextClock); nextClock += period; }
            gs_host_process(h, ns, sink, nullptr);
        }
    };
    gs_snapshot s{};
    gs_host_midi_in(h, ns, 0, &FA, 1); run(0.1);
    gs_host_snapshot(h, &s);
    CHECK(s.playing == 0);                              // off by default: Start is not followed
    gs_host_clock_in(h, 1);
    gs_host_midi_in(h, ns, 0, &FA, 1); run(0.1);
    gs_host_snapshot(h, &s);
    CHECK(s.playing == 0 && ons.empty());               // waiting for the first clock
    period = 25'000'000; nextClock = ns + 3'000'000;   // 100 BPM
    run(3.0);
    gs_host_snapshot(h, &s);
    CHECK(s.clock_following == 1);
    CHECK(std::abs(s.bpm - 100) < 0.5);
    REQUIRE(ons.size() > 10);
    CHECK(ons[0] == clocks[0]);                         // the downbeat is the first clock
    auto onGrid = [&](std::size_t from) {               // every eighth on every twelfth clock since Start
        int off = 0;
        for (std::size_t i = from; i < ons.size(); ++i) {
            uint64_t best = UINT64_MAX;
            for (std::size_t c = 0; c < clocks.size(); c += 12) best = std::min(best, ons[i] > clocks[c] ? ons[i] - clocks[c] : clocks[c] - ons[i]);
            if (best > 1'500'000 && ons[i] < clocks.back()) ++off;   // (a note rendered ahead of the last clock sent is not judged)
        }
        return off;
    };
    CHECK_EQ(onGrid(0), 0);
    const std::size_t before = ons.size();
    period = 20'000'000;                                // the sender speeds up to 125 BPM
    run(3.0);
    gs_host_snapshot(h, &s);
    CHECK(std::abs(s.bpm - 125) < 0.5);
    CHECK_EQ(onGrid(before + 6), 0);                    // with the clocks again once the change has settled
    CHECK(ons.size() - before >= 11);                   // 3 s of eighths at 125
    gs_host_midi_in(h, nextClock, 0, &FC, 1); run(0.1);
    gs_host_snapshot(h, &s);
    CHECK(s.playing == 0);
    period = 0; run(0.7);
    gs_host_snapshot(h, &s);
    CHECK(s.clock_following == 0);                      // the clock stopped coming: the tempo is ours again
    gs_host_destroy(h);
}

TEST_CASE("MIDI clock in: Song Position and Continue go on with the music the song has at that point") {
    const char* scene = R"({ "seed": 7, "tempo": 120, "tonic": "D", "scale": "dorian", "voices": [
        { "id": "a", "engine": "turing", "channel": 1, "step": "1/8", "humanize": { "timing": 0 } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "steps": { "density": 0.7 }, "humanize": { "timing": 0 } } ] })";
    struct Note { double beat; uint8_t ch, note; };
    static std::vector<Note> got;
    static uint64_t zeroNs; static double beatNs; static double offsetBeats;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i)
            if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
                got.push_back({offsetBeats + static_cast<double>(static_cast<int64_t>(ev[i].host_ns - zeroNs)) / beatNs, static_cast<uint8_t>(ev[i].bytes[0] & 15), ev[i].bytes[1]});
    };
    // a session following a clock at 120 from `fromSixteenths`: the notes, by beat of the song
    auto session = [&](int fromSixteenths, double seconds) -> gs_snapshot {
        got.clear();
        char err[256];
        gs_host* h = gs_host_create();
        CHECK(gs_host_load_json(h, scene, err, 256) == 1);
        gs_host_clock_in(h, 1);
        uint64_t ns = 1'000'000;
        const uint64_t period = 20'833'333;             // 120 BPM
        if (fromSixteenths > 0) {
            const uint8_t spp[3] = {0xF2, static_cast<uint8_t>(fromSixteenths & 0x7F), static_cast<uint8_t>(fromSixteenths >> 7)};
            gs_host_midi_in(h, ns, 0, spp, 3);
        }
        const uint8_t go = fromSixteenths > 0 ? 0xFB : 0xFA, F8 = 0xF8;
        gs_host_midi_in(h, ns, 0, &go, 1);
        uint64_t next = ns + 2'000'000;
        zeroNs = next; beatNs = period * 24.0; offsetBeats = fromSixteenths / 4.0;
        for (const uint64_t end = ns + static_cast<uint64_t>(seconds * 1e9); ns < end; ns += 1'000'000) {
            if (ns >= next) { gs_host_midi_in(h, next, 0, &F8, 1); next += period; }
            gs_host_process(h, ns, sink, nullptr);
        }
        gs_snapshot s{}; gs_host_snapshot(h, &s);
        gs_host_destroy(h);
        return s;
    };
    session(0, 12.0);
    const std::vector<Note> whole = got;
    REQUIRE(whole.size() > 30);
    const gs_snapshot s = session(32, 6.0);             // bar 3 (8 quarters in)
    const std::vector<Note> later = got;
    REQUIRE(later.size() > 10);
    CHECK(std::abs(later.front().beat - 8.0) < 0.01);   // the first note is the song's at bar 3, on the first clock
    CHECK(s.bar >= 2 + 2);                              // and the bars count on from there
    std::size_t i0 = 0;
    while (i0 < whole.size() && whole[i0].beat < 8.0 - 0.01) ++i0;
    std::size_t same = 0, compared = 0;
    for (std::size_t j = 0; j < later.size() && i0 + j < whole.size(); ++j) {
        if (later[j].beat > 19.5) break;                 // within what the whole session played
        ++compared;
        const Note& a = whole[i0 + j];
        if (std::abs(a.beat - later[j].beat) < 0.01 && a.ch == later[j].ch && a.note == later[j].note) ++same;
    }
    CHECK(compared > 10);
    CHECK_EQ(same, compared);                           // the same music as the song has there
}

TEST_CASE("plug-in blocks: the host's transport and beat drive the music, events at sample offsets") {
    const char* scene = R"({ "tempo": 100, "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8",
        "steps": { "density": 1 }, "humanize": { "timing": 0 } } ] })";
    struct Got { std::vector<int64_t> ons, offs; int64_t base = 0; uint32_t frames = 0; bool inBlock = true; };
    static Got g;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i) {
            if (ev[i].host_ns >= g.frames) g.inBlock = false;
            const uint8_t k = ev[i].bytes[0] & 0xF0;
            if (k == 0x90 && ev[i].bytes[2] > 0) g.ons.push_back(g.base + static_cast<int64_t>(ev[i].host_ns));
            else if (k == 0x80 || k == 0x90) g.offs.push_back(g.base + static_cast<int64_t>(ev[i].host_ns));
        }
    };
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    const double sr = 48000;
    gs_block b{}; b.sample_rate = sr; b.frames = 256; b.has_beat = 1; b.bpm = 120;
    int64_t sample = 0; double beat = 0;
    auto run = [&](double sec, bool playing) {
        for (int64_t end = sample + static_cast<int64_t>(sec * sr); sample < end; sample += b.frames) {
            b.sample_time = sample; b.beat = beat; b.playing = playing ? 1 : 0;
            g.base = sample; g.frames = b.frames;
            gs_host_process_block(h, &b, sink, nullptr);
            if (playing) beat += b.frames / sr * b.bpm / 60;
        }
    };
    run(0.5, false);
    CHECK(g.ons.empty());                               // the host's transport is stopped
    // the host plays from beat 1.3: the music is the song's from there, its next eighth at 1.5
    beat = 1.3;
    const int64_t start = sample;
    run(4.0, true);
    REQUIRE(g.ons.size() > 8);
    CHECK(g.inBlock);
    auto sampleOf = [&](double bt) { return start + static_cast<int64_t>(std::llround((bt - 1.3) * 60 / 120 * sr)); };
    CHECK(std::llabs(g.ons[0] - sampleOf(1.5)) <= 1);
    bool grid = true;                                   // every eighth on the host's beat, to the sample
    for (std::size_t i = 0; i < g.ons.size(); ++i) if (std::llabs(g.ons[i] - sampleOf(1.5 + 0.5 * static_cast<double>(i))) > 1) grid = false;
    CHECK(grid);
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    CHECK(s.playing == 1 && std::abs(s.bpm - 120) < 1e-9);
    // the host's tempo moves: the music keeps to its beat
    b.bpm = 90; g.ons.clear();
    const int64_t at = sample; const double atBeat = beat;
    run(3.0, true);
    REQUIRE(g.ons.size() > 6);
    bool slower = true;
    for (int64_t on : g.ons) {
        const double bt = atBeat + static_cast<double>(on - at) / sr * 90 / 60;
        if (std::abs(bt * 2 - std::round(bt * 2)) * 60 / 90 / 2 * sr > 1.5) slower = false;   // on an eighth, within a sample or so
    }
    CHECK(slower);
    // a loop back: again, from where the loop lands
    beat = 8.0; g.ons.clear();
    const int64_t loopAt = sample;
    run(1.0, true);
    REQUIRE(!g.ons.empty());
    CHECK(std::llabs(g.ons[0] - loopAt) <= 1);
    // a change of meter cuts at the next bar line: the music keeps to the host's beat after it
    const char* three = R"({ "tempo": 100, "beatsPerBar": 3, "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8",
        "steps": { "density": 1 }, "humanize": { "timing": 0 } } ] })";
    REQUIRE(gs_host_change_json(h, three, -1, err, 256) == 1);
    g.ons.clear();
    const int64_t cutFrom = sample; const double cutBeat = beat;
    run(3.0, true);
    gs_host_snapshot(h, &s);
    CHECK_EQ(s.beats_per_bar, 3);
    REQUIRE(g.ons.size() > 6);
    bool kept = true;
    for (int64_t on : g.ons) {
        const double bt = cutBeat + static_cast<double>(on - cutFrom) / sr * 90 / 60;
        if (std::abs(bt * 2 - std::round(bt * 2)) * 60 / 90 / 2 * sr > 1.5) kept = false;
    }
    CHECK(kept);
    bool unbroken = true;                               // and without starting again: an eighth after every eighth
    for (std::size_t i = 1; i < g.ons.size(); ++i) if (std::llabs(g.ons[i] - g.ons[i - 1] - 16000) > 1) unbroken = false;
    CHECK(unbroken);
    // the transport stops: every note off, nothing more
    const std::size_t offsBefore = g.offs.size();
    run(0.2, false);
    gs_host_snapshot(h, &s);
    CHECK(s.playing == 0);
    CHECK(g.offs.size() >= offsBefore);
    const std::size_t onsStopped = g.ons.size();
    run(1.0, false);
    CHECK_EQ(g.ons.size(), onsStopped);
    CHECK(g.inBlock);
    gs_host_destroy(h);
}

TEST_CASE("plug-in blocks: started mid-song, the music is what the song has there") {
    const char* scene = R"({ "seed": 11, "tempo": 120, "tonic": "A", "scale": "aeolian", "voices": [
        { "id": "a", "engine": "turing", "channel": 1, "step": "1/16", "humanize": { "timing": 0 } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "steps": { "density": 0.6 }, "humanize": { "timing": 0 } } ] })";
    struct Note { double beat; uint8_t ch, note; };
    static std::vector<Note> got;
    static double blockBeat; static double beatsPerSample;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i)
            if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
                got.push_back({blockBeat + static_cast<double>(ev[i].host_ns) * beatsPerSample, static_cast<uint8_t>(ev[i].bytes[0] & 15), ev[i].bytes[1]});
    };
    auto session = [&](double fromBeat, double toBeat) {
        got.clear();
        char err[256];
        gs_host* h = gs_host_create();
        CHECK(gs_host_load_json(h, scene, err, 256) == 1);
        gs_block b{}; b.sample_rate = 48000; b.frames = 128; b.has_beat = 1; b.bpm = 120; b.playing = 1;
        beatsPerSample = 120.0 / 60 / 48000;
        double beat = fromBeat;
        for (int64_t sample = 0; beat < toBeat; sample += b.frames) {
            b.sample_time = sample; b.beat = beat; blockBeat = beat;
            gs_host_process_block(h, &b, sink, nullptr);
            beat += b.frames * beatsPerSample;
        }
        gs_host_destroy(h);
        return got;
    };
    const std::vector<Note> whole = session(0, 24), later = session(10.3, 24);
    REQUIRE(later.size() > 20);
    std::size_t i0 = 0;
    while (i0 < whole.size() && whole[i0].beat < 10.3) ++i0;
    std::size_t same = 0, compared = 0;
    for (std::size_t j = 0; j < later.size() && i0 + j < whole.size() && later[j].beat < 23.5; ++j) {
        ++compared;
        const Note& a = whole[i0 + j];
        if (std::abs(a.beat - later[j].beat) < 1e-3 && a.ch == later[j].ch && a.note == later[j].note) ++same;
    }
    CHECK(compared > 20);
    CHECK_EQ(same, compared);
}

TEST_CASE("a change of meter: the old scene plays nothing of the bar after its last (no note cut short)") {
    struct Ev { uint64_t ns; uint8_t ch, note; bool on; };
    static std::vector<Ev> evs;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i) {
            const uint8_t k = ev[i].bytes[0] & 0xF0;
            if (k == 0x90 || k == 0x80) evs.push_back({ev[i].host_ns, static_cast<uint8_t>(ev[i].bytes[0] & 15), ev[i].bytes[1], k == 0x90 && ev[i].bytes[2] > 0});
        }
    };
    int blips = 0, cuts = 0;
    for (int seed = 1; seed <= 40; ++seed) {
        char a[512], b[512];
        std::snprintf(a, sizeof a, R"({ "seed": %d, "tempo": 120, "tonic": "C", "scale": "major-pentatonic", "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 1 }, "humanize": { "timing": 40 } } ] })", seed);
        std::snprintf(b, sizeof b, R"({ "seed": %d, "beatsPerBar": 3, "tempo": 120, "tonic": "C", "scale": "major-pentatonic", "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 1 }, "humanize": { "timing": 40 } } ] })", seed + 100);
        evs.clear();
        char err[256];
        gs_host* h = gs_host_create();
        REQUIRE(gs_host_load_json(h, a, err, 256) == 1);
        gs_host_play(h);
        uint64_t ns = 1'000'000;
        auto run = [&](double sec) { for (uint64_t end = ns + static_cast<uint64_t>(sec * 1e9); ns < end; ns += 1'000'000) gs_host_process(h, ns, sink, nullptr); };
        run(1.3);
        if (gs_host_change_json(h, b, -1, err, 256) == 1) ++cuts;
        run(2.5);
        gs_host_destroy(h);
        std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.ns < y.ns; });
        std::array<uint64_t, 128> onAt{};
        for (const Ev& e : evs) {
            if (e.ch != 0) continue;
            if (e.on) onAt[e.note] = e.ns;
            else if (onAt[e.note] && e.ns - onAt[e.note] < 60'000'000) { ++blips; onAt[e.note] = 0; }   // an eighth's note ends after ~250 ms
            else onAt[e.note] = 0;
        }
    }
    CHECK_EQ(cuts, 40);
    CHECK_EQ(blips, 0);
}

TEST_CASE("recording: from the next bar line, a MIDI file with a conductor and a named track per voice") {
    const char* scene = R"({ "name": "Rec", "seed": 2, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "name": "Upper", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 1 }, "humanize": { "timing": 0 } },
        { "id": "b", "name": "Lower", "engine": "steps", "channel": 2, "step": "1/4", "steps": { "density": 1 }, "humanize": { "timing": 0 } } ] })";
    auto sink = [](void*, const gs_midi*, int) {};
    char err[256];
    gs_host* h = gs_host_create();
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    int len = 0;
    CHECK(gs_host_record_smf(h, &len) == nullptr);      // nothing yet
    gs_host_play(h);
    uint64_t ns = 1'000'000;
    auto run = [&](double sec) { for (uint64_t end = ns + static_cast<uint64_t>(sec * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, sink, nullptr); };
    run(0.7);                                           // into the first bar
    gs_host_record(h, 1);
    run(0.05);
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    CHECK_EQ(s.recording, 2);
    run(3.0);
    gs_host_set_tempo(h, 90);
    run(3.0);
    gs_host_record(h, 0);
    run(0.5);
    gs_host_snapshot(h, &s);
    CHECK_EQ(s.recording, 0);
    CHECK(s.recorded > 20);
    unsigned char* f = gs_host_record_smf(h, &len);
    REQUIRE(f != nullptr);
    std::vector<uint8_t> b(f, f + len);
    gs_free(reinterpret_cast<char*>(f));
    REQUIRE(len > 14);
    CHECK(b[0] == 'M' && b[1] == 'T' && b[2] == 'h' && b[3] == 'd');
    CHECK_EQ(b[9], 1);                                  // type 1
    CHECK_EQ((b[10] << 8) | b[11], 3);                  // conductor, Upper, Lower
    // read the tracks
    std::size_t at = 14;
    int tempos = 0, metres = 0, onsOff = 0;
    std::vector<std::string> names;
    bool aligned = true, balanced = true;
    for (int tr = 0; tr < 3; ++tr) {
        REQUIRE(at + 8 <= b.size());
        REQUIRE(b[at] == 'M' && b[at + 1] == 'T' && b[at + 2] == 'r' && b[at + 3] == 'k');
        const std::size_t n = (b[at + 4] << 24) | (b[at + 5] << 16) | (b[at + 6] << 8) | b[at + 7];
        std::size_t i = at + 8; const std::size_t endTr = i + n;
        REQUIRE(endTr <= b.size());
        uint32_t tick = 0; int sounding = 0;
        auto vlq = [&]() { uint32_t v = 0; uint8_t c; do { c = b[i++]; v = (v << 7) | (c & 0x7F); } while (c & 0x80); return v; };
        while (i < endTr) {
            tick += vlq();
            const uint8_t st = b[i++];
            if (st == 0xFF) {
                const uint8_t type = b[i++]; const uint32_t l = vlq();
                if (type == 0x03) names.emplace_back(reinterpret_cast<const char*>(&b[i]), l);
                if (type == 0x51) ++tempos;
                if (type == 0x58) ++metres;
                i += l;
            } else {
                const uint8_t d1 = b[i++], d2 = b[i++]; (void)d1;
                if ((st & 0xF0) == 0x90 && d2 > 0) { ++sounding; ++onsOff; if (tr == 2 && tick % 480 != 0) aligned = false; }
                else if ((st & 0xF0) == 0x80 || (st & 0xF0) == 0x90) --sounding;
            }
        }
        if (sounding != 0) balanced = false;
        at = endTr;
    }
    CHECK(names.size() == 3 && names[0] == "Rec" && names[1] == "Upper" && names[2] == "Lower");
    CHECK_EQ(tempos, 2);                                // 120, then 90
    CHECK_EQ(metres, 1);
    CHECK(onsOff > 20);
    CHECK(aligned);                                     // the quarter-note voice on the beats: bar-aligned from the start
    CHECK(balanced);                                    // every note ends
    gs_host_destroy(h);
}

TEST_CASE("host: an edited scene takes over at the bar line without stopping; untouched voices play on note for note") {
    const char* base = R"({ "seed": 9, "tempo": 120, "tonic": "D", "scale": "dorian",
        "form": { "sections": [ { "name": "A", "bars": 2 }, { "name": "B", "bars": 4 }, { "name": "C", "bars": 2 } ] },
        "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.8 } },
                    { "id": "b", "engine": "steps", "channel": 2, "step": "1/8" } ] })";
    const char* edited = R"({ "seed": 9, "tempo": 120, "tonic": "D", "scale": "dorian",
        "form": { "sections": [ { "name": "A", "bars": 2 }, { "name": "B", "bars": 6 }, { "name": "C", "bars": 2 } ] },
        "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.8 } },
                    { "id": "b", "engine": "steps", "channel": 2, "step": "1/8", "octave": 1 },
                    { "id": "c", "engine": "turing", "channel": 3, "step": "1/16" } ] })";
    static std::vector<std::array<uint8_t, 3>> outA, outB;   // channel-1 notes: with the change, and without
    auto sinkA = [](void*, const gs_midi* ev, int n) { for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 15) == 0) outA.push_back({ev[i].bytes[0], ev[i].bytes[1], ev[i].bytes[2]}); };
    auto sinkB = [](void*, const gs_midi* ev, int n) { for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 15) == 0) outB.push_back({ev[i].bytes[0], ev[i].bytes[1], ev[i].bytes[2]}); };
    char err[256];
    gs_host* h = gs_host_create(); gs_host* r = gs_host_create();
    REQUIRE(gs_host_load_json(h, base, err, 256) == 1);
    REQUIRE(gs_host_load_json(r, base, err, 256) == 1);
    gs_host_play(h); gs_host_play(r);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) { gs_host_process(h, ns, sinkA, nullptr); gs_host_process(r, ns, sinkB, nullptr); } };
    run(5.0);                                          // bar 3: in section B
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    CHECK_EQ(s.form_section, 1);
    const uint32_t gen = s.scene_generation;
    REQUIRE(gs_host_change_json(h, edited, -1, err, 256) == 1);
    run(0.01); gs_host_snapshot(h, &s);
    CHECK_EQ(s.scene_generation, gen);                // not yet: at the bar line
    CHECK_EQ(s.voice_count, 2);
    CHECK_EQ(gs_host_voice_count(h), 3);
    CHECK(gs_host_change_json(h, edited, -1, err, 256) == 0);   // one at a time
    run(4.0);
    gs_host_snapshot(h, &s);
    CHECK(s.playing != 0);
    CHECK_EQ(s.scene_generation, gen + 1);            // taken
    CHECK_EQ(s.voice_count, 3);
    CHECK_EQ(s.form_section, 1);                      // still B, now six bars long
    CHECK(s.voices[1].octave == 1);
    run(2.5);                                          // past bar 7, where B would have ended
    gs_host_snapshot(h, &s);
    CHECK_EQ(s.form_section, 1);
    CHECK(outA.size() > 20);
    CHECK(outA == outB);                               // voice a, untouched, as if nothing had changed
    // stopped: a change is a load
    gs_host_stop(h); run(0.1);
    CHECK(gs_host_change_json(h, base, -1, err, 256) == 1);
    CHECK_EQ(gs_host_voice_count(h), 2);
    // another meter: a fresh start at the next bar line, without stopping
    char waltz[] = R"({ "beatsPerBar": 3, "tempo": 120, "voices": [ { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "steps": { "density": 1 } } ] })";
    gs_host_play(h); run(1.3);                               // 0.65 bars of 4/4 in
    gs_host_snapshot(h, &s);
    const uint32_t g0 = s.scene_generation;
    REQUIRE(gs_host_change_json(h, waltz, -1, err, 256) == 1);
    CHECK(gs_host_change_json(h, waltz, -1, err, 256) == 0);  // one at a time
    run(0.2); gs_host_snapshot(h, &s);
    CHECK_EQ(s.scene_generation, g0);                        // not before the bar line
    CHECK_EQ(s.beats_per_bar, 4);
    outA.clear();
    run(1.5);                                                // past 2.0 s: the bar line
    gs_host_snapshot(h, &s);
    CHECK(s.playing != 0);
    CHECK_EQ(s.scene_generation, g0 + 1);
    CHECK_EQ(s.beats_per_bar, 3);
    CHECK(s.position_beats > 0.5 && s.position_beats < 3.5);   // its own start at the bar line (about 2 beats ago; 6 without the cut)
    CHECK(outA.size() > 2);                                  // and sounding
    CHECK(gs_host_change_json(h, waltz, -1, err, 256) == 1); // the next change is taken
    gs_host_destroy(h); gs_host_destroy(r);
}
