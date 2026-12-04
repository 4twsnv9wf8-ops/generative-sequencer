// Phase 5b: live MIDI input — live voices, harmony from the keyboard, controller bindings and
// learning, pads, and exact resumption with input in flight.
#include <algorithm>
#include "genseq/engine.hpp"
#include "genseq/harmony.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parse(const std::string& text, std::string* err = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (err) *err = e; else std::printf("  parse: %s\n", e.c_str()); }
    return sc;
}
bool loads(const std::string& text, std::string* err) {
    Json j; SceneConfig sc;
    if (!Json::parse(text, j, err) || !parseScene(j, sc, err)) return false;
    Engine e; return e.prepare(sc, err);
}
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end, MusicalTime window = noteValue(1, 96)) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + window);
        buf.clear();
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
void noteOn(Engine& e, MusicalTime t, int note, int vel = 100, int ch = 0) { REQUIRE(e.input().push({t, 0, static_cast<uint8_t>(0x90 | ch), static_cast<uint8_t>(note), static_cast<uint8_t>(vel)})); }
void noteOff(Engine& e, MusicalTime t, int note, int ch = 0) { REQUIRE(e.input().push({t, 0, static_cast<uint8_t>(0x80 | ch), static_cast<uint8_t>(note), 0})); }
void cc(Engine& e, MusicalTime t, int n, int v, int ch = 0) { REQUIRE(e.input().push({t, 0, static_cast<uint8_t>(0xB0 | ch), static_cast<uint8_t>(n), static_cast<uint8_t>(v)})); }
std::vector<OutEvent> notesOn(const std::vector<OutEvent>& all, int channel) {
    std::vector<OutEvent> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == channel) out.push_back(x);
    return out;
}
std::vector<OutEvent> notesOff(const std::vector<OutEvent>& all, int channel) {
    std::vector<OutEvent> out;
    for (const auto& x : all) if (((x.status & 0xF0) == 0x80 || ((x.status & 0xF0) == 0x90 && x.d2 == 0)) && (x.status & 15) == channel) out.push_back(x);
    return out;
}
const char* kLiveTint = R"({ "seed": 5, "tempo": 120, "tonic": "A", "scale": "aeolian", "voices": [
    { "id": "kb", "engine": "live", "channel": 1, "live": { "channel": "any" } },
    { "id": "t", "engine": "tintinnabuli", "channel": 2, "register": "A3", "range": ["A2", "A4"],
      "tintinnabuli": { "source": "kb", "positions": [-1], "triad": "minor", "triadTonic": "A", "unison": "exclude", "register": "keep", "duration": "source" } } ] })";
int rootOf(const Engine& e) { return chordRootPitchClass(e.harmony()); }
} // namespace

TEST_CASE("input: chords are recognised and named in the key") {
    const HarmonicContext C = makeContext(0, "major"), Cm = makeContext(0, "natural-minor");
    struct Case { std::initializer_list<int> pcs; int bass; const HarmonicContext* key; int root; int degree; int acc; ChordShape shape; int mark; bool upper; };
    const Case cases[] = {
        {{0, 4, 7}, 0, &C, 0, 0, 0, ChordShape::Triad, 0, true},           // I
        {{2, 5, 9, 0}, 2, &C, 2, 1, 0, ChordShape::Seventh, 0, false},     // ii7
        {{4, 7, 10, 0}, 4, &C, 0, 0, 0, ChordShape::Seventh, 0, true},     // C7 in first inversion: still C
        {{11, 2, 5}, 11, &C, 11, 6, 0, ChordShape::Triad, 1, false},       // vii°
        {{10, 2, 5}, 10, &C, 10, 6, -1, ChordShape::Triad, 0, true},       // bVII
        {{8, 0, 3}, 8, &Cm, 8, 5, 0, ChordShape::Triad, 0, true},          // VI in C minor
        {{7, 0}, 0, &C, 0, 0, 0, ChordShape::Power, 0, true},              // C5 (the bass decides between C and G)
        {{0, 5, 7}, 0, &C, 0, 0, 0, ChordShape::Sus4, 0, true},
        {{11, 2, 5, 8}, 11, &C, 11, 6, 0, ChordShape::Seventh, 1, false},  // vii°7
    };
    for (const auto& c : cases) {
        const PitchClassSet played = PitchClassSet::of(c.pcs);
        const DetectedChord d = detectChord(played, c.bass, *c.key);
        CHECK_EQ(d.root, c.root);
        CHECK_EQ(static_cast<int>(d.symbol.degree), c.degree);
        CHECK_EQ(static_cast<int>(d.symbol.accidental), c.acc);
        CHECK(d.symbol.shape == c.shape);
        CHECK_EQ(static_cast<int>(d.symbol.mark), c.mark);
        CHECK(d.symbol.upper == c.upper);
        HarmonicContext h = *c.key;                          // and it sounds as played
        applyChordSymbol(h, d.symbol);
        CHECK_EQ(chordRootPitchClass(h), c.root);
        CHECK((chordPitchClasses(h).mask & played.mask) == played.mask);
    }
    // a single note: the scale's own triad on it, or a major triad outside the scale
    DetectedChord d = detectChord(PitchClassSet::of({9}), 9, C);
    HarmonicContext h = C; applyChordSymbol(h, d.symbol);
    CHECK(chordPitchClasses(h) == PitchClassSet::of({9, 0, 4}));
    d = detectChord(PitchClassSet::of({8}), 8, C);
    h = C; applyChordSymbol(h, d.symbol);
    CHECK(chordPitchClasses(h) == PitchClassSet::of({8, 0, 3}));
    CHECK_EQ(detectChord(PitchClassSet{}, -1, C).root, -1);
}

TEST_CASE("input: a live voice sounds what is played, and a tintinnabuli voice answers and lets go with it") {
    Engine e; std::string err; REQUIRE(e.prepare(parse(kLiveTint), &err));
    noteOn(e, kQuarter, 69); noteOff(e, 2 * kQuarter, 69);          // A4 → the T-voice's E (first below)
    noteOn(e, 3 * kQuarter, 72); noteOn(e, 4 * kQuarter, 74);       // legato: C5 then D5, C5 released late
    noteOff(e, 4 * kQuarter + kQuarter / 2, 72); noteOff(e, 5 * kQuarter, 74);
    const auto all = renderTo(e, 2 * kBar);
    const auto kbOn = notesOn(all, 0), kbOff = notesOff(all, 0), tOn = notesOn(all, 1), tOff = notesOff(all, 1);
    REQUIRE(kbOn.size() == 3u && kbOff.size() == 3u);
    CHECK(kbOn[0].time == kQuarter && kbOn[0].d1 == 69 && kbOn[0].d2 == 100);
    CHECK(kbOff[0].time == 2 * kQuarter);
    REQUIRE(tOn.size() == 3u && tOff.size() == 3u);
    CHECK(tOn[0].time == kQuarter && tOn[0].d1 == 64);              // E4: the A-minor triad tone below A4
    CHECK(tOff[0].time == 2 * kQuarter);                            // released with its source
    CHECK(tOn[1].d1 == 69 && tOn[2].d1 == 72);                      // C5 → A4; D5 → C5
    CHECK(tOff[1].time == 4 * kQuarter);                            // the next answer replaces the first …
    CHECK(tOff[2].time == 5 * kQuarter);                            // … and the late release of C5 does not end D5's answer
}

TEST_CASE("input: live notes can be pulled to the scale or the chord, filtered and passed on to canons") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 1, "tempo": 120, "voices": [
        { "id": "kb", "engine": "live", "channel": 1, "live": { "channel": 2, "range": ["C3", "B5"], "quantize": "scale", "velocity": 90, "transpose": 12 } },
        { "id": "c", "engine": "canon", "channel": 3, "canon": { "source": "kb", "mode": "events", "delay": "1/4", "interval": 0 } } ] })"), &err));
    noteOn(e, 0, 61, 40, 1);                     // C#4 → C4 (ties go down), + 12
    noteOn(e, kQuarter, 66, 40, 1);              // F#4 → F4 … nearest below and above are F and G: F
    noteOn(e, 2 * kQuarter, 61, 40, 0);          // channel 1: ignored
    noteOn(e, 3 * kQuarter, 30, 40, 1);          // below the range: ignored
    const auto all = renderTo(e, 2 * kBar);
    const auto kb = notesOn(all, 0), c = notesOn(all, 2);
    REQUIRE(kb.size() == 2u);
    CHECK(kb[0].d1 == 72 && kb[0].d2 == 90 && kb[1].d1 == 77);
    REQUIRE(c.size() == 2u);
    CHECK(c[0].time == kQuarter && c[0].d1 == 72 && c[1].time == 2 * kQuarter);
}

TEST_CASE("input: chords played on the keyboard become the harmony at the bar line, and the timeline waits") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "harmony": { "progression": ["I", "IV", "V", "I"], "rhythm": "1 bars" },
        "voices": [ { "id": "d", "engine": "drone", "channel": 1, "drone": { "mode": "chord" } } ],
        "input": { "harmony": { "range": ["C2", "B3"] } } })"), &err));
    renderTo(e, kQuarter);
    CHECK_EQ(rootOf(e), 0);
    noteOn(e, kQuarter, 50); noteOn(e, kQuarter + 30, 53); noteOn(e, kQuarter + 60, 57);   // D F A
    noteOn(e, kQuarter + 90, 74);                                   // above the split: not part of the chord
    renderTo(e, kBar - kTick);
    CHECK_EQ(rootOf(e), 0);                                         // waits for the bar line
    renderTo(e, kBar + kTick);
    CHECK_EQ(rootOf(e), 2);
    CHECK(chordPitchClasses(e.harmony()) == PitchClassSet::of({2, 5, 9}));
    renderTo(e, 4 * kBar);
    CHECK_EQ(rootOf(e), 2);                                         // held: the progression waits
    CHECK(e.harmonyState().hold);
    static OutBuffer out; out.clear();
    e.apply(cmdHarmonyResume(HarmonyQuantize::Now), out);
    renderTo(e, 4 * kBar + kTick);
    CHECK_EQ(rootOf(e), 5);                                         // continues with IV: the played chord used nothing up
    renderTo(e, 5 * kBar + kTick);
    CHECK_EQ(rootOf(e), 7);
}

TEST_CASE("input: a chord is read once its notes have arrived, and a late note corrects it") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "voices": [ { "id": "d", "engine": "drone", "channel": 1, "drone": { "mode": "chord" } } ],
        "input": { "harmony": { "quantize": "now", "gather": 40, "holdTimeline": false } } })"), &err));
    const MusicalTime ms = kQuarter * 2 / 1000;                    // 120 bpm
    const MusicalTime t0 = kBar;
    noteOn(e, t0, 57); noteOn(e, t0 + 10 * ms, 60);                 // A, C …
    renderTo(e, t0 + 30 * ms);
    CHECK_EQ(rootOf(e), 0);                                         // not yet
    renderTo(e, t0 + 60 * ms);
    CHECK_EQ(rootOf(e), 9);                                         // A–C: A minor (the bass)
    noteOn(e, t0 + 70 * ms, 53);                                    // F, just after: F major seventh? no — F A C
    renderTo(e, t0 + 70 * ms + kTick);
    CHECK_EQ(rootOf(e), 5);                                         // corrected at once
    CHECK(!e.harmonyState().hold);
}

TEST_CASE("input: key mode moves the tonal centre, major or minor from the third") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "voices": [ { "id": "d", "engine": "drone", "channel": 1 } ],
        "input": { "harmony": { "mode": "key", "channel": 16, "quantize": "beat" } } })"), &err));
    noteOn(e, kQuarter / 3, 45, 90, 15); noteOn(e, kQuarter / 3, 48, 90, 15); noteOn(e, kQuarter / 3, 52, 90, 15);   // A C E
    renderTo(e, kQuarter + kTick);
    CHECK_EQ(e.harmony().tonic, 9);
    CHECK(e.harmony().scaleIndex == ScaleLibrary::builtin().indexOf("natural-minor"));
    noteOff(e, kBar, 45, 15); noteOff(e, kBar, 48, 15); noteOff(e, kBar, 52, 15);
    noteOn(e, kBar, 43, 90, 15); noteOn(e, kBar, 47, 90, 15);       // G B: G major
    renderTo(e, kBar + kQuarter + kTick);
    CHECK_EQ(e.harmony().tonic, 7);
    CHECK(e.harmony().scaleIndex == ScaleLibrary::builtin().indexOf("major"));
}

TEST_CASE("input: a bound controller moves its target, with soft takeover") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "voices": [ { "id": "m", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } } ],
        "input": { "cc": [ { "cc": 1, "to": "density" }, { "cc": 2, "channel": 3, "to": "space", "pickup": false, "range": [0.2, 0.6] },
                           { "cc": 3, "to": "harmonyTension" } ] } })"), &err));
    cc(e, 10, 1, 0);
    renderTo(e, kQuarter);
    CHECK_EQ(e.macro(Macro::Density), 500);                         // far from where the macro is: nothing yet
    cc(e, kQuarter + 1, 1, 70);                                     // crosses 500 (551): caught
    cc(e, kQuarter + 2, 1, 0);
    renderTo(e, kQuarter * 2);
    CHECK_EQ(e.macro(Macro::Density), 0);
    cc(e, kQuarter * 2, 2, 127, 0);                                 // wrong channel
    renderTo(e, kQuarter * 3);
    CHECK_EQ(e.macro(Macro::Space), 500);
    cc(e, kQuarter * 3, 2, 0, 2);                                   // no pickup: at once, scaled to its range
    renderTo(e, kQuarter * 4);
    CHECK_EQ(e.macro(Macro::Space), 200);
    cc(e, kQuarter * 4, 3, 1);                                      // within a step of the scene's tension (0): caught at once
    cc(e, kQuarter * 4 + 1, 3, 64);
    renderTo(e, kQuarter * 5);
    CHECK_EQ(e.harmonyState().tensionPermille, 1000 * 64 / 127);
}

TEST_CASE("input: learning binds the next controller, replacing what it was bound to") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "voices": [ { "id": "tm", "engine": "turing", "pattern": { "rhythm": "x" } } ],
        "input": { "cc": [ { "cc": 21, "to": "density" } ] } })"), &err));
    static OutBuffer out; out.clear();
    e.apply(cmdLearnCc(InputTarget::Macro, static_cast<int>(Macro::Tension)), out);
    CHECK(e.learning());
    cc(e, 100, 21, 64, 4);                                          // cc 21 now moves tension (and no longer density)
    cc(e, 200, 21, 127, 4);
    renderTo(e, kQuarter);
    CHECK(!e.learning());
    REQUIRE(e.ccBindings().size() == 1u);
    CHECK(e.ccBindings()[0].target == InputTarget::Macro && e.ccBindings()[0].arg == static_cast<int>(Macro::Tension));
    CHECK_EQ(e.macro(Macro::Tension), 1000);
    CHECK_EQ(e.macro(Macro::Density), 500);
    e.apply(cmdLearnCc(InputTarget::TuringKnob, 0), out);           // a voice's knob, −1 … 1
    cc(e, kQuarter, 30, 127);
    cc(e, kQuarter + 1, 30, 0);
    renderTo(e, kQuarter * 2);
    CHECK_EQ(e.voice(0).cfg.turing.knob, -1000);
    e.apply(cmdClearCc(InputTarget::Macro, static_cast<int>(Macro::Tension)), out);
    CHECK_EQ(e.ccBindings().size(), 1u);
    e.apply(cmdLearnCc(InputTarget::Macro, 3), out);
    e.apply(cmdLearnCancel(), out);
    CHECK(!e.learning());
}

TEST_CASE("input: pads and a sustain pedal act on the harmony and on voices") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(R"({ "seed": 2, "tempo": 120, "harmony": { "progression": ["I", "IV", "V", "vi"], "rhythm": "4 bars" },
        "voices": [ { "id": "kb", "engine": "live", "channel": 1 },
                    { "id": "m", "engine": "steps", "channel": 2, "pattern": { "pitch": [0, 1, 2], "rhythm": "x" }, "mutation": { "every": "external" } } ],
        "input": { "notes": [ { "note": 36, "channel": 10, "do": "advance", "quantize": "beat" },
                              { "note": "C#2", "channel": 10, "do": "mutate", "voice": "m" },
                              { "note": 38, "channel": 10, "do": "hold", "quantize": "now" } ],
                   "cc": [ { "cc": 64, "to": "hold" } ] } })"), &err));
    noteOn(e, kQuarter / 2, 36, 100, 9);
    const auto a = renderTo(e, kQuarter + kTick);
    CHECK_EQ(rootOf(e), 5);                                         // IV at the beat
    CHECK(notesOn(a, 0).empty());                                   // the pad does not play the live voice
    noteOn(e, 2 * kQuarter, 38, 100, 9);                            // hold (a toggle)
    renderTo(e, kBar * 6);
    CHECK_EQ(rootOf(e), 5);
    noteOn(e, kBar * 6, 38, 100, 9);                                // and let go
    renderTo(e, kBar * 6 + kTick);
    CHECK(!e.harmonyState().hold);
    cc(e, kBar * 7, 64, 127);                                       // the pedal down holds, up resumes
    renderTo(e, kBar * 7 + kTick);
    CHECK(e.harmonyState().hold);
    cc(e, kBar * 8, 64, 0);
    renderTo(e, kBar * 8 + kTick);
    CHECK(!e.harmonyState().hold);
    const int before = static_cast<int>(e.voice(1).mem.historySize());
    noteOn(e, kBar * 9, 37, 100, 9);
    renderTo(e, kBar * 10);
    CHECK(static_cast<int>(e.voice(1).mem.historySize()) > before);                         // mutated
}

TEST_CASE("input: save and resume with notes held, a chord waiting and a controller half caught") {
    const char* text = R"({ "seed": 9, "tempo": 110, "tonic": "A", "scale": "aeolian", "harmony": { "progression": ["i", "iv", "v", "i"], "rhythm": "1 bars" },
      "voices": [
        { "id": "kb", "engine": "live", "channel": 1, "live": { "range": ["C4", "C7"], "quantize": "chord" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "register": "A3", "range": ["A2", "A4"],
          "tintinnabuli": { "source": "kb", "positions": [-1, 1], "triad": "minor", "unison": "exclude", "register": "keep", "duration": "source" } },
        { "id": "e", "engine": "echo", "channel": 3, "echo": { "source": "kb", "time": "3/16", "repeats": 3 } },
        { "id": "m", "engine": "turing", "channel": 4, "pattern": { "rhythm": "x-x" } } ],
      "input": { "harmony": { "range": ["C2", "B3"] }, "cc": [ { "cc": 1, "to": "motion" } ] } })";
    const SceneConfig sc = parse(text);
    auto feed = [&](Engine& e, MusicalTime from, MusicalTime to) {
        // a fixed performance: the same input for both runs, given when its time comes
        for (MusicalTime t = 0; t < 12 * kBar; t += kQuarter / 2) {
            if (t < from || t >= to) continue;
            const int k = static_cast<int>(t / (kQuarter / 2));
            const int pitch = 69 + (k * 5) % 12;
            noteOn(e, t + 7, pitch, 60 + k % 40);
            if (k % 3 != 1) noteOff(e, t + kQuarter / 3, pitch);   // some notes are held across the next
            else noteOff(e, t + kQuarter + kQuarter / 4, pitch);
            if (k % 8 == 3) { noteOn(e, t, 45 + (k % 5)); noteOn(e, t + 11, 52); noteOff(e, t + kQuarter, 45 + (k % 5)); noteOff(e, t + kQuarter, 52); }
            if (k % 4 == 0) cc(e, t + 3, 1, (k * 13) % 128);
        }
    };
    auto run = [&](Engine& e, MusicalTime from, MusicalTime to) {
        std::vector<OutEvent> all;
        for (MusicalTime t = from; t < to; t += kQuarter / 2) {     // input arrives a little ahead of each render
            feed(e, t, t + kQuarter / 2);
            const auto part = renderTo(e, t + kQuarter / 2);
            all.insert(all.end(), part.begin(), part.end());
        }
        return all;
    };
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    run(a, 0, 5 * kBar + kQuarter / 2);
    Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
    const auto tail = run(a, 5 * kBar + kQuarter / 2, 12 * kBar);
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, re, &err));
    const auto tailB = run(b, 5 * kBar + kQuarter / 2, 12 * kBar);
    CHECK(notesOn(tail, 1).size() > 20u && notesOn(tail, 2).size() > 20u);
    CHECK(tail == tailB);
    // every note that starts also ends: live releases reach the answers
    Engine c; REQUIRE(c.prepare(sc, &err));
    const auto whole = run(c, 0, 14 * kBar);
    for (int ch = 0; ch < 3; ++ch) CHECK_EQ(notesOn(whole, ch).size(), notesOff(whole, ch).size());
}

TEST_CASE("input: a performance file plays the input, and the live preset answers it") {
    SceneConfig sc; std::string err;
    REQUIRE(loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/live_tintinnabuli.json", sc, nullptr, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    std::string text; REQUIRE(readFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/performances/live_tintinnabuli_player.json", text));
    Json pj; REQUIRE(Json::parse(text, pj, &err));
    std::vector<TimedCommand> perf; REQUIRE(parsePerformance(pj, e, perf, &err));
    CHECK(std::is_sorted(perf.begin(), perf.end(), [](const TimedCommand& a, const TimedCommand& b) { return a.at < b.at; }));
    std::vector<OutEvent> all;
    static OutBuffer buf;
    std::size_t next = 0;
    for (MusicalTime t = 0; t < 18 * kBar;) {                       // as genseq-render does
        MusicalTime t1 = std::min(18 * kBar, t + noteValue(1, 96));
        if (next < perf.size()) t1 = std::min(t1, std::max(t, perf[next].at));
        buf.clear();
        while (next < perf.size() && perf[next].at <= t) {
            if (perf[next].input) REQUIRE(e.input().push(perf[next].ev)); else e.apply(perf[next].cmd, buf);
            ++next;
        }
        if (t1 > t) { t = t1; e.render(t, buf); }
        all.insert(all.end(), buf.begin(), buf.end());
    }
    const auto kb = notesOn(all, 0), t = notesOn(all, 1), bass = notesOn(all, 4);
    CHECK_EQ(kb.size(), 36u);                                       // every melody note …
    CHECK_EQ(t.size(), 36u);                                        // … is answered
    for (std::size_t k = 0; k < kb.size() && k < t.size(); ++k) CHECK(t[k].time == kb[k].time && t[k].d1 < kb[k].d1);
    REQUIRE(bass.size() == 8u);                                     // one bass note per played chord, on the bar line
    const int roots[] = {9, 5, 0, 7, 9, 2, 4, 9};
    for (std::size_t k = 0; k < bass.size(); ++k) {
        CHECK_EQ(bass[k].time, static_cast<MusicalTime>(k == 0 ? 0 : 2 * k * kBar));
        CHECK_EQ(bass[k].d1 % 12, roots[k]);
    }
    CHECK(e.macro(Macro::Space) < 500);                             // the swell came back down
    CHECK(notesOff(all, 0).size() == kb.size() && notesOff(all, 1).size() == t.size());
}

TEST_CASE("input: configuration errors are reported") {
    std::string err;
    const std::string base = R"({ "voices": [ { "id": "m", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } } ], "input": )";
    CHECK(!loads(base + R"({ "cc": [ { "cc": 1, "to": "nothing" } ] } })", &err));
    CHECK(!loads(base + R"({ "cc": [ { "cc": 1, "to": "turingKnob", "voice": "m" } ] } })", &err));
    CHECK(err.find("Turing") != std::string::npos);
    CHECK(!loads(base + R"({ "notes": [ { "note": 36, "do": "mutate" } ] } })", &err));
    CHECK(!loads(base + R"({ "notes": [ { "note": 36, "do": "mutate", "voice": "ghost" } ] } })", &err));
    CHECK(!loads(base + R"({ "harmony": { "mode": "scale" } } })", &err));
    CHECK(!loads(base + R"({ "harmony": { "channel": 17 } } })", &err));
    CHECK(!loads(base + R"({ "cc": [ { "cc": 1, "to": "density", "range": [0, 2] } ] } })", &err));
    CHECK(loads(base + R"({ "harmony": { "mode": "key", "channel": "any" }, "notes": [ { "note": "C1", "do": "resolve" } ] } })", &err));
    CHECK(!loads(R"({ "voices": [ { "id": "kb", "engine": "live", "live": { "quantize": "mode" } } ] })", &err));
    CHECK(!loads(R"({ "voices": [ { "id": "kb", "engine": "live" }, { "id": "c", "engine": "canon", "canon": { "source": "kb", "mode": "pattern" } } ] })", &err));
}
