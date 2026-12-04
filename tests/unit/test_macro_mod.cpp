// Macro modulation: an LFO or random modulator on each macro, on top of where it is set.
#include <algorithm>
#include <cstdio>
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
