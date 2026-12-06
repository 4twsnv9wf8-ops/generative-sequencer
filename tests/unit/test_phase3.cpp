// Phase 3: harmonic timeline (spec §8), chordal voice leading (§21), counterpoint (§20), extended tintinnabuli.
#include <algorithm>
#include <map>
#include <set>
#include "genseq/counterpoint.hpp"
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {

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
std::vector<OutEvent> renderRange(Engine& e, MusicalTime end, MusicalTime window = noteValue(1, 96)) {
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
constexpr MusicalTime kBar = kQuarter * 4;

PitchClassSet pcsOf(std::initializer_list<int> l) { return PitchClassSet::of(l); }
PitchClassSet chordOf(const char* sym, int tonic, const char* scale) {
    HarmonicContext h = makeContext(tonic, scale);
    ChordSymbol c;
    if (!parseChordSymbol(sym, c)) { std::printf("  cannot parse %s\n", sym); return {}; }
    applyChordSymbol(h, c);
    return chordPitchClasses(h);
}
bool diatonic(const char* sym, int tonic, const char* scale) {
    HarmonicContext h = makeContext(tonic, scale);
    ChordSymbol c; parseChordSymbol(sym, c); applyChordSymbol(h, c);
    return h.chordPcs == 0;
}
// The harmony in force at the start of each bar.
std::vector<HarmonicContext> harmonyByBar(const std::string& text, int bars) {
    std::vector<HarmonicContext> out;
    SceneConfig sc = parse(text);
    Engine e; std::string err;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return out; }
    for (int b = 0; b < bars; ++b) {
        renderRange(e, b * kBar + 1);
        out.push_back(e.harmony());
    }
    return out;
}
std::string scene(const std::string& harmony, const std::string& voices = R"({ "id": "s", "engine": "steps", "step": "1/4", "pattern": { "pitch": [0], "rhythm": "x" } })",
                  const char* tonic = "C", const char* scale = "major") {
    return std::string(R"({ "tonic": ")") + tonic + R"(", "scale": ")" + scale + R"(", "tempo": 120, "harmony": )" + harmony +
           R"(, "voices": [ )" + voices + " ] }";
}
int rootPc(const HarmonicContext& h) { return chordRootPitchClass(h); }

// Sounding notes (MIDI) of one voice at a time, from note-on/off events.
std::map<MusicalTime, std::set<int>> soundingAt(const std::string& text, int voice, MusicalTime end, std::vector<MusicalTime> times) {
    SceneConfig sc = parse(text);
    Engine e; std::string err;
    std::map<MusicalTime, std::set<int>> out;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return out; }
    auto ev = renderRange(e, end);
    for (MusicalTime t : times) {
        std::map<int, int> on;
        for (const auto& x : ev) {
            if (x.time > t) break;
            if (x.voice != voice && !((x.status & 0xF0) == 0x80 && x.voice < 0)) continue;
            if ((x.status & 0xF0) == 0x90 && x.d2 > 0) ++on[x.d1];
            else if ((x.status & 0xF0) == 0x80 && on[x.d1] > 0 && x.voice == voice) --on[x.d1];
        }
        for (auto [p, n] : on) if (n > 0) out[t].insert(p);
    }
    return out;
}
struct Note { MusicalTime on; int pitch; };
std::vector<Note> onsets(const std::string& text, int voice, MusicalTime end) {
    SceneConfig sc = parse(text);
    Engine e; std::string err;
    std::vector<Note> out;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return out; }
    for (const auto& x : renderRange(e, end)) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && x.voice == voice) out.push_back({x.time, x.d1});
    return out;
}
PitchClassSet pcsOfNotes(const std::set<int>& s) { PitchClassSet p; for (int m : s) p.mask |= static_cast<uint16_t>(1u << (m % 12)); return p; }

bool resumeMatches(const std::string& text, MusicalTime mid, MusicalTime end) {
    SceneConfig sc = parse(text);
    Engine a; std::string err;
    if (!a.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return false; }
    renderRange(a, mid);
    Json st = saveRuntimeState(a), re;
    if (!Json::parse(st.dump(), re, &err)) return false;
    auto tail = renderRange(a, end);
    Engine b;
    if (!b.prepare(sc, &err) || !loadRuntimeState(b, re, &err)) { std::printf("  resume: %s\n", err.c_str()); return false; }
    return !tail.empty() && tail == renderRange(b, end);
}

} // namespace

// =========================================================================== chord symbols
TEST_CASE("chords: roman numerals take their quality from the scale unless the numeral says otherwise") {
    CHECK(chordOf("I", 0, "major") == pcsOf({0, 4, 7}));
    CHECK(chordOf("ii7", 0, "major") == pcsOf({2, 5, 9, 0}));
    CHECK(chordOf("V7", 0, "major") == pcsOf({7, 11, 2, 5}));
    CHECK(chordOf("viiø7", 0, "major") == pcsOf({11, 2, 5, 9}));
    CHECK(diatonic("viiø7", 0, "major"));
    CHECK(chordOf("IVsus4", 0, "major") == pcsOf({5, 11, 0}));     // diatonic fourth above F is B
    CHECK(chordOf("Iadd9", 0, "major") == pcsOf({0, 4, 7, 2}));
    CHECK(chordOf("vi9", 0, "major") == pcsOf({9, 0, 4, 7, 11}));
    CHECK(chordOf("5", 0, "major") == pcsOf({7, 11, 2}));                 // a bare degree: diatonic
    // contradictions and accidentals give the written quality on that root
    CHECK(chordOf("iv", 0, "major") == pcsOf({5, 8, 0}));                 // borrowed minor iv
    CHECK(!diatonic("iv", 0, "major"));
    CHECK(chordOf("bVII", 0, "major") == pcsOf({10, 2, 5}));
    CHECK(chordOf("bVII", 4, "aeolian") == pcsOf({2, 6, 9}));            // D major in E minor: measured from the major scale
    CHECK(chordOf("bVI", 4, "aeolian") == pcsOf({0, 4, 7}));
    CHECK(diatonic("bVI", 4, "aeolian"));
    CHECK(chordOf("bIII", 0, "major") == pcsOf({3, 7, 10}));
    CHECK(chordOf("#iv°", 0, "major") == pcsOf({6, 9, 0}));
    CHECK(chordOf("V", 9, "aeolian") == pcsOf({4, 8, 11}));               // the major dominant in A minor
    CHECK(chordOf("V7", 9, "aeolian") == pcsOf({4, 8, 11, 2}));
    CHECK(chordOf("i", 9, "aeolian") == pcsOf({9, 0, 4}));
    CHECK(diatonic("i", 9, "aeolian"));
    CHECK(chordOf("Imaj7", 0, "major") == pcsOf({0, 4, 7, 11}));
    CHECK(chordOf("viio7", 9, "harmonic-minor") == pcsOf({8, 11, 2, 5}));  // fully diminished
    ChordSymbol c;
    CHECK(!parseChordSymbol("H", c));
    CHECK(!parseChordSymbol("Iv", c));
    CHECK(!parseChordSymbol("VIII", c));
    CHECK(!parseChordSymbol("Ifoo", c));
}

// =========================================================================== the timeline
TEST_CASE("harmony: a written progression, its durations, key changes and looping") {
    auto h = harmonyByBar(scene(R"({ "progression": ["I", { "chord": "vi", "bars": 2 }, "IV", { "chord": "I", "key": "G" }, "V"], "rhythm": "1 bars" })"), 13);
    REQUIRE(h.size() == 13);
    const int roots[] = {0, 9, 9, 5, 7, 2, 0, 9, 9, 5, 7, 2, 0};   // the key of G persists until the loop
    for (int b = 0; b < 13; ++b) CHECK_EQ(rootPc(h[static_cast<std::size_t>(b)]), roots[b]);
    CHECK_EQ(h[4].tonic, 7);
    CHECK_EQ(h[6].tonic, 0);
    auto once = harmonyByBar(scene(R"({ "progression": ["I", "IV"], "rhythm": "1 bars", "loop": false })"), 5);
    CHECK_EQ(rootPc(once[4]), 5);                                  // stays on the last chord
    auto pd = harmonyByBar(scene(R"({ "progression": [{ "chord": "IV", "pedal": "I" }, "V"], "pedal": "V", "rhythm": "1 bars" })"), 2);
    CHECK_EQ(pd[0].pedalDegree, 0);
    CHECK_EQ(pd[1].pedalDegree, 4);
}

TEST_CASE("harmony: cycle of fifths, by chord or by key, in either direction") {
    auto d = harmonyByBar(scene(R"({ "mode": "fifths", "rhythm": "1 bars" })"), 8);
    const int down[] = {0, 5, 11, 4, 9, 2, 7, 0};                  // I IV vii° iii vi ii V I
    for (int b = 0; b < 8; ++b) { CHECK_EQ(rootPc(d[static_cast<std::size_t>(b)]), down[b]); CHECK_EQ(d[static_cast<std::size_t>(b)].tonic, 0); }
    auto k = harmonyByBar(scene(R"({ "mode": "fifths", "move": "key", "direction": "up", "rhythm": "1 bars" })"), 4);
    const int keys[] = {0, 7, 2, 9};
    for (int b = 0; b < 4; ++b) { CHECK_EQ(k[static_cast<std::size_t>(b)].tonic, keys[b]); CHECK_EQ(rootPc(k[static_cast<std::size_t>(b)]), keys[b]); }
}

TEST_CASE("harmony: relative major and minor; slow modal drift") {
    auto r = harmonyByBar(scene(R"({ "mode": "relative", "rhythm": "1 bars" })"), 4);
    CHECK_EQ(r[0].tonic, 0); CHECK_EQ(r[1].tonic, 9); CHECK_EQ(r[2].tonic, 0);
    CHECK(chordPitchClasses(r[1]) == pcsOf({9, 0, 4}));
    CHECK(r[1].scale == makeContext(9, "aeolian").scale);
    auto rm = harmonyByBar(scene(R"({ "mode": "relative", "rhythm": "1 bars" })", R"({ "id": "s", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } })", "E", "aeolian"), 2);
    CHECK_EQ(rm[1].tonic, 7);                                      // E minor → G major
    auto m = harmonyByBar(scene(R"({ "mode": "modal-drift", "rhythm": "1 bars", "stay": 0.2 })", R"({ "id": "s", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } })", "D", "dorian"), 40);
    const char* path[] = {"lydian", "ionian", "mixolydian", "dorian", "aeolian", "phrygian"};
    auto pos = [&](const HarmonicContext& h) { for (int i = 0; i < 6; ++i) if (h.scale == makeContext(2, path[i]).scale) return i; return -1; };
    CHECK_EQ(pos(m[0]), 3);
    std::set<int> visited;
    for (std::size_t b = 0; b < m.size(); ++b) {
        CHECK_EQ(m[b].tonic, 2);
        int p = pos(m[b]); CHECK(p >= 0); visited.insert(p);
        if (b) CHECK(std::abs(p - pos(m[b - 1])) <= 1);
    }
    CHECK(visited.size() >= 3);
}

TEST_CASE("harmony: weighted and common-tone transitions are seeded and follow their rules") {
    auto ct = harmonyByBar(scene(R"({ "mode": "common-tone", "rhythm": "1 bars" })"), 24);
    for (std::size_t b = 1; b < ct.size(); ++b) {
        CHECK(rootPc(ct[b]) != rootPc(ct[b - 1]));
        CHECK(PitchClassSet{static_cast<uint16_t>(chordPitchClasses(ct[b]).mask & chordPitchClasses(ct[b - 1]).mask)}.count() >= 1);
    }
    // a table that only allows I → V → vi → IV → I
    const char* w = R"({ "mode": "weighted", "rhythm": "1 bars", "weights": [[0,0,0,0,1,0,0],[1,0,0,0,0,0,0],[1,0,0,0,0,0,0],[1,0,0,0,0,0,0],[0,0,0,0,0,1,0],[0,0,0,1,0,0,0],[1,0,0,0,0,0,0]], "commonTones": 0 })";
    auto wt = harmonyByBar(scene(w), 9);
    const int roots[] = {0, 7, 9, 5, 0, 7, 9, 5, 0};
    for (int b = 0; b < 9; ++b) CHECK_EQ(rootPc(wt[static_cast<std::size_t>(b)]), roots[b]);
    auto f1 = harmonyByBar(scene(R"({ "mode": "weighted", "rhythm": "1 bars" })"), 30), f2 = harmonyByBar(scene(R"({ "mode": "weighted", "rhythm": "1 bars" })"), 30);
    std::set<int> rs;
    for (std::size_t b = 0; b < f1.size(); ++b) { CHECK_EQ(rootPc(f1[b]), rootPc(f2[b])); rs.insert(rootPc(f1[b])); if (b) CHECK(rootPc(f1[b]) != rootPc(f1[b - 1])); }
    CHECK(rs.size() >= 4);
    auto t = harmonyByBar(scene(R"({ "mode": "fifths", "rhythm": "1 bars", "tension": 1.0 })"), 4);
    for (auto& h : t) CHECK_EQ(chordPitchClasses(h).count(), 4);
    auto rh = harmonyByBar(scene(R"({ "mode": "fifths", "rhythm": ["1 bars", "2 bars"] })"), 6);
    const int r2[] = {0, 5, 5, 11, 4, 4};
    for (int b = 0; b < 6; ++b) CHECK_EQ(rootPc(rh[static_cast<std::size_t>(b)]), r2[b]);
}

TEST_CASE("harmony: a key change from the interface keeps the progression's numerals") {
    SceneConfig sc = parse(scene(R"({ "progression": ["I", "IV", "V", "I"], "rhythm": "1 bars" })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    renderRange(e, kBar / 2);
    static OutBuffer out;
    Command c{CommandType::SetHarmony}; c.a = 2; c.b = ScaleLibrary::builtin().indexOf("major"); c.c = 1;   // D major at the next bar
    e.apply(c, out);
    renderRange(e, kBar + 1);
    CHECK_EQ(e.harmony().tonic, 2);
    CHECK_EQ(rootPc(e.harmony()), 7);                               // IV of D
    renderRange(e, 2 * kBar + 1);
    CHECK_EQ(rootPc(e.harmony()), 9);                               // V of D
}

TEST_CASE("harmony: scene errors are explained") {
    std::string err;
    CHECK(!loads(scene(R"({ "progression": ["I", "Q"] })"), &err)); CHECK(err.find("Q") != std::string::npos);
    CHECK(!loads(scene(R"({ "mode": "sideways" })"), &err));
    CHECK(!loads(scene(R"({ "mode": "progression" })"), &err));
    CHECK(!loads(scene(R"({ "mode": "modal-drift", "modes": ["nonesuch"] })"), &err));
    CHECK(!loads(scene(R"({ "mode": "fifths", "rhythm": "0 bars" })"), &err));
}

// =========================================================================== voice leading
TEST_CASE("voice leading: smallest movement, common tones held, chords complete, no crossing") {
    VoicingSpec s; s.voices = 4; s.low = 55; s.high = 79; s.bassLow = 36; s.bassHigh = 55;
    int a[8], b[8];
    const int prevI[4] = {48, 60, 64, 67};                           // C3 | C4 E4 G4
    CHECK_EQ(voiceLead(pcsOf({5, 9, 0}), 5, -1, prevI, 4, s, b), 4);  // → IV
    CHECK_EQ(b[0], 53);  CHECK_EQ(b[1], 60); CHECK_EQ(b[2], 65); CHECK_EQ(b[3], 69);
    CHECK_EQ(voiceLead(pcsOf({7, 11, 2, 5}), 7, -1, prevI, 4, s, b), 4);   // → V7: C moves to B, E to F (or D), G held
    CHECK_EQ(b[0], 43); CHECK(b[3] == 67);
    CHECK(pcsOfNotes({b[0], b[1], b[2], b[3]}) .count() >= 3);
    // exhaustive check of the properties over many chord pairs
    Rng rng(5, 6);
    int checked = 0;
    for (int trial = 0; trial < 300; ++trial) {
        HarmonicContext h = makeContext(0, "major");
        { const int root = static_cast<int>(rng.below(7)); const bool sev = rng.below(3) == 0;   // sequenced: argument order is unspecified
          setDiatonicChord(h, root, sev ? ChordShape::Seventh : ChordShape::Triad); }
        const PitchClassSet c1 = chordPitchClasses(h);
        int n1 = voiceLead(c1, chordRootPitchClass(h), -1, nullptr, 0, s, a);
        REQUIRE(n1 == 4);
        { const int root = static_cast<int>(rng.below(7)); const bool sev = rng.below(3) == 0;   // sequenced: argument order is unspecified
          setDiatonicChord(h, root, sev ? ChordShape::Seventh : ChordShape::Triad); }
        const PitchClassSet c2 = chordPitchClasses(h);
        int n2 = voiceLead(c2, chordRootPitchClass(h), -1, a, 4, s, b);
        REQUIRE(n2 == 4);
        CHECK_EQ(b[0] % 12, chordRootPitchClass(h));                 // root in the bass
        for (int i = 1; i < 4; ++i) { CHECK(c2.has(b[i])); CHECK(b[i] >= s.low && b[i] <= s.high); CHECK(b[i] > b[i - 1]); }
        if (c2.count() == 3) CHECK(pcsOfNotes({b[0], b[1], b[2], b[3]}) == c2);   // triads: complete
        for (int i = 1; i < 4; ++i) if (c2.has(a[i])) {                // a common tone in an upper voice stays, unless it is now doubled elsewhere
            bool held = false; for (int k = 1; k < 4; ++k) held |= b[k] == a[i];
            if (!held) for (int k = 1; k < 4; ++k) held |= (b[k] % 12) == (a[i] % 12);
            CHECK(held);
        }
        ++checked;
    }
    CHECK_EQ(checked, 300);
}

TEST_CASE("voice leading: inversions, pedal bass, spacing and parallel fifths") {
    VoicingSpec s; s.voices = 4; s.low = 55; s.high = 79; s.bassLow = 36; s.bassHigh = 55;
    int b[8];
    s.inversion = 1;
    voiceLead(pcsOf({0, 4, 7}), 0, -1, nullptr, 0, s, b); CHECK_EQ(b[0] % 12, 4);
    s.inversion = 2;
    voiceLead(pcsOf({0, 4, 7}), 0, -1, nullptr, 0, s, b); CHECK_EQ(b[0] % 12, 7);
    s.inversion = 3;
    voiceLead(pcsOf({7, 11, 2, 5}), 7, -1, nullptr, 0, s, b); CHECK_EQ(b[0] % 12, 5);
    s.inversion = -1; s.bass = VoicingSpec::Bass::Pedal;
    voiceLead(pcsOf({7, 11, 2}), 7, 0, nullptr, 0, s, b); CHECK_EQ(b[0] % 12, 0);   // V over a tonic pedal
    s.bass = VoicingSpec::Bass::Root;
    s.spacing = VoicingSpec::Spacing::Close;
    voiceLead(pcsOf({0, 4, 7}), 0, -1, nullptr, 0, s, b); CHECK(b[3] - b[1] <= 12);
    s.spacing = VoicingSpec::Spacing::Open;
    voiceLead(pcsOf({0, 4, 7}), 0, -1, nullptr, 0, s, b); CHECK(b[3] - b[1] > 12);
    // C major → D major (chromatic): the nearest motion moves everything up a tone in parallel
    s.spacing = VoicingSpec::Spacing::Close; s.parallelPermille = 1000;
    const int prev[4] = {48, 60, 64, 67};
    voiceLead(pcsOf({2, 6, 9}), 2, -1, prev, 4, s, b);
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) {
            const int i0 = (prev[j] - prev[i]) % 12, i1 = (b[j] - b[i]) % 12;
            const bool par = i0 == i1 && (i0 == 0 || i0 == 7) && (b[i] - prev[i]) * (b[j] - prev[j]) > 0 && b[i] != prev[i];
            CHECK(!par);
        }
}

// =========================================================================== the chords engine
TEST_CASE("chords engine: holds voice-led chords, keeping common tones sounding across changes") {
    const std::string s = scene(R"({ "progression": ["I", "vi", "IV", "V7"], "rhythm": "1 bars" })",
        R"({ "id": "c", "engine": "chords", "register": "C4", "range": ["E3", "G5"], "chords": { "voices": 4 } })");
    auto at = soundingAt(s, 0, 5 * kBar, {kBar / 2, kBar + kBar / 2, 2 * kBar + kBar / 2, 3 * kBar + kBar / 2});
    CHECK(pcsOfNotes(at[kBar / 2]) == pcsOf({0, 4, 7}));
    CHECK(pcsOfNotes(at[kBar + kBar / 2]) == pcsOf({9, 0, 4}));
    CHECK(pcsOfNotes(at[2 * kBar + kBar / 2]) == pcsOf({5, 9, 0}));
    CHECK(pcsOfNotes(at[3 * kBar + kBar / 2]).count() >= 3);
    for (auto& [t, notes] : at) CHECK_EQ(notes.size(), 4u);
    auto on = onsets(s, 0, 2 * kBar);
    int second = 0;
    for (auto& n : on) second += n.on == kBar;
    CHECK(second < 4);                                               // C and E are held into vi, not struck again
}

TEST_CASE("chords engine: shapes, custom collections, tension and parts with their own rhythms") {
    auto q = soundingAt(scene(R"({ "progression": ["I"] })", R"({ "id": "c", "engine": "chords", "register": "C4", "range": ["C3", "C6"], "chords": { "voices": 3, "bass": "none", "chord": "quartal" } })"), 0, kBar, {kBar / 2});
    CHECK(pcsOfNotes(q[kBar / 2]) == pcsOf({0, 5, 11}));            // C F B: diatonic fourths
    auto cu = soundingAt(scene(R"({ "progression": ["IV"] })", R"({ "id": "c", "engine": "chords", "register": "C4", "range": ["C3", "C6"], "chords": { "voices": 3, "bass": "none", "chord": [2, 7] } })"), 0, kBar, {kBar / 2});
    CHECK(pcsOfNotes(cu[kBar / 2]) == pcsOf({5, 7, 0}));            // root, 2nd and 5th above F
    auto te = soundingAt(scene(R"({ "progression": ["I", "IV"], "rhythm": "1 bars" })", R"({ "id": "c", "engine": "chords", "register": "C4", "range": ["C3", "C6"], "chords": { "voices": 4, "bass": "none", "tension": 1.0 } })"), 0, 2 * kBar, {kBar / 2, kBar + kBar / 2});
    CHECK(pcsOfNotes(te[kBar / 2]) == pcsOf({0, 4, 7, 11}));
    CHECK(pcsOfNotes(te[kBar + kBar / 2]) == pcsOf({5, 9, 0, 4}));
    // parts: bass on every beat, the others in their own patterns (quarter-note steps)
    const std::string p = scene(R"({ "progression": ["I"] })", R"({ "id": "c", "engine": "chords", "step": "1/4", "register": "C4", "range": ["E3", "G5"], "gate": 0.5,
        "chords": { "voices": 3, "parts": ["xxxx", "x.x.", ".x--"] } })");
    auto on = onsets(p, 0, kBar);
    std::map<MusicalTime, int> count;
    for (auto& n : on) ++count[n.on];
    CHECK_EQ(count[0], 2); CHECK_EQ(count[kQuarter], 2); CHECK_EQ(count[2 * kQuarter], 2); CHECK_EQ(count[3 * kQuarter], 1);
    std::string err;
    CHECK(!loads(scene(R"({ "progression": ["I"] })", R"({ "id": "c", "engine": "chords", "chords": { "parts": ["xq"] } })"), &err));
    CHECK(!loads(scene(R"({ "progression": ["I"] })", R"({ "id": "c", "engine": "chords", "chords": { "voices": 12 } })"), &err));
}

// =========================================================================== voices following the harmony
TEST_CASE("following: a pattern moves with the chord root by the nearer way; chord tones can be favoured") {
    const std::string s = scene(R"({ "progression": ["I", "IV", "V", "vi"], "rhythm": "1 bars" })",
        R"({ "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "range": ["C3", "C6"], "pattern": { "pitch": [0, 2, 4, 2], "rhythm": "xxxx" } })");
    auto on = onsets(s, 0, 4 * kBar);
    REQUIRE(on.size() == 16);
    const int want[16] = {60, 64, 67, 64, 65, 69, 72, 69, 55, 59, 62, 59, 57, 60, 64, 60};   // IV up a fourth, V down a fourth, vi down a third
    for (int i = 0; i < 16; ++i) CHECK_EQ(on[static_cast<std::size_t>(i)].pitch, want[i]);
    auto none = onsets(scene(R"({ "progression": ["I", "IV"], "rhythm": "1 bars" })",
        R"({ "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "chordFollow": "none", "pattern": { "pitch": [0, 2, 4, 2], "rhythm": "xxxx" } })"), 0, 2 * kBar);
    REQUIRE(none.size() == 8);
    CHECK_EQ(none[4].pitch, 60);
    // chord tones: a weighted Turing line lands mostly on chord tones
    auto ratio = [&](const char* follow) {
        std::string t = scene(R"({ "mode": "weighted", "rhythm": "1 bars" })",
            std::string(R"({ "id": "t", "engine": "turing", "step": "1/8", "register": "C4", "range": ["C3", "C6"], "weights": "equal", "chordFollow": ")") + follow + R"(", "turing": { "length": 16, "knob": 0 } })");
        SceneConfig sc = parse(t); Engine e; std::string err; e.prepare(sc, &err);
        int hit = 0, all = 0;
        static OutBuffer buf;
        for (MusicalTime x = 0; x < 64 * kBar;) {
            x += noteValue(1, 96); buf.clear(); e.render(x, buf);
            for (auto& ev : buf) if ((ev.status & 0xF0) == 0x90 && ev.d2 > 0) { ++all; hit += chordPitchClasses(e.harmony()).has(ev.d1); }
        }
        return all ? 1000 * hit / all : 0;
    };
    const int r0 = ratio("root"), r2 = ratio("tones");
    CHECK(r2 > r0 + 200);
    CHECK(r2 > 700);
}

TEST_CASE("following: chord drones and a bass that follows the pedal or the root inside its range") {
    const std::string s = scene(R"({ "progression": ["I", "IV", { "chord": "V", "pedal": "I" }, "vi"], "rhythm": "1 bars" })",
        R"({ "id": "b", "engine": "drone", "register": "C2", "range": ["C2", "B2"], "drone": { "mode": "bass" } },
           { "id": "d", "engine": "drone", "register": "C4", "range": ["G3", "G4"], "channel": 2, "drone": { "mode": "chord" } })");
    auto b = soundingAt(s, 0, 4 * kBar, {kBar / 2, kBar + kBar / 2, 2 * kBar + kBar / 2, 3 * kBar + kBar / 2});
    const int bass[4] = {36, 41, 36, 45};
    int k = 0;
    for (auto& [t, notes] : b) { REQUIRE(notes.size() == 1u); CHECK_EQ(*notes.begin(), bass[k++]); }
    auto d = soundingAt(s, 1, 4 * kBar, {kBar / 2, kBar + kBar / 2, 2 * kBar + kBar / 2, 3 * kBar + kBar / 2});
    CHECK(pcsOfNotes(d[kBar / 2]) == pcsOf({0, 4, 7}));
    CHECK(pcsOfNotes(d[kBar + kBar / 2]) == pcsOf({5, 9, 0}));
    CHECK(pcsOfNotes(d[2 * kBar + kBar / 2]) == pcsOf({7, 11, 2}));
    for (auto& [t, notes] : d) for (int m : notes) CHECK(m >= 55 && m <= 67);
}

TEST_CASE("harmony: save and resume in the middle of a generated progression") {
    CHECK(resumeMatches(scene(R"({ "mode": "weighted", "rhythm": ["1 bars", "3 beats"], "tension": 0.4 })",
        R"({ "id": "c", "engine": "chords", "step": "1/8", "register": "C4", "chords": { "voices": 4, "parts": ["x...x...", "..x...x.", "x.x.x.x.", ".x.x.x.x"] } },
           { "id": "t", "engine": "turing", "step": "1/8", "register": "C5", "channel": 2, "chordFollow": "tones", "turing": { "length": 8, "knob": 0.5 } },
           { "id": "d", "engine": "drone", "register": "C2", "range": ["C2", "B2"], "channel": 3, "drone": { "mode": "bass" } })"),
        5 * kBar + kQuarter + 7 * kTick, 30 * kBar));
    CHECK(resumeMatches(scene(R"({ "mode": "modal-drift", "rhythm": "2 bars" })",
        R"({ "id": "c", "engine": "chords", "register": "C4", "chords": { "voices": 3, "bass": "none" } })"), 9 * kBar + 5, 40 * kBar));
}

// =========================================================================== counterpoint
namespace {
struct VNote { MusicalTime on; int pitch; int voice; };
std::vector<VNote> allOnsets(const std::string& text, MusicalTime end) {
    SceneConfig sc = parse(text);
    Engine e; std::string err;
    std::vector<VNote> out;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return out; }
    for (const auto& x : renderRange(e, end)) if ((x.status & 0xF0) == 0x90 && x.d2 > 0) out.push_back({x.time, x.d1, x.voice});
    std::stable_sort(out.begin(), out.end(), [](const VNote& a, const VNote& b) { return a.on < b.on; });
    return out;
}
// Pairs (source pitch sounding at the onset, line pitch) for each note of the line.
struct Pair { MusicalTime on; int src; int line; bool strong; };
std::vector<Pair> pairsOf(const std::vector<VNote>& ns, int srcVoice, int lineVoice) {
    std::vector<Pair> out;
    int cur = -1; MusicalTime curOn = -1;
    for (const auto& n : ns) {
        if (n.voice == srcVoice) { cur = n.pitch; curOn = n.on; }
        else if (n.voice == lineVoice && cur >= 0) out.push_back({n.on, cur, n.pitch, n.on == curOn});
    }
    return out;
}
std::string cpScene(const std::string& cp, const char* lineExtra = "", const char* cantus = nullptr, int seed = 1) {
    const std::string cf = cantus ? cantus :
        R"({ "id": "cf", "engine": "turing", "step": "1/2", "register": "D3", "range": ["G2", "D4"], "gate": 0.95, "turing": { "length": 16, "knob": 0.0, "density": 8 } })";
    return std::string(R"({ "tonic": "D", "scale": "dorian", "tempo": 90, "seed": )") + std::to_string(seed) + R"(, "voices": [ )" + cf +
           R"(, { "id": "cp", "engine": "counterpoint", "step": "1/2", "register": "A3", "range": ["D3", "D5"], "channel": 2 )" + lineExtra +
           R"(, "counterpoint": )" + cp + " } ] }";
}
bool inDorianD(int m) { return PitchClassSet::of({2, 4, 5, 7, 9, 11, 0}).has(m); }
} // namespace

TEST_CASE("counterpoint rules: dissonance, parallel and hidden perfect intervals") {
    CHECK(!cpDissonant(64, 60, true));    // major third
    CHECK(!cpDissonant(67, 60, true));    // fifth
    CHECK(cpDissonant(65, 60, true));     // fourth above the bass
    CHECK(!cpDissonant(65, 60, false));   // fourth between upper voices
    CHECK(cpDissonant(66, 60, false));    // tritone
    CHECK(cpDissonant(62, 60, true));
    CHECK(cpDissonant(71, 60, true));
    CHECK(cpParallelPerfect(67, 60, 69, 62));       // fifths, both up
    CHECK(cpParallelPerfect(72, 60, 74, 62));       // octaves
    CHECK(!cpParallelPerfect(67, 60, 65, 62));      // contrary
    CHECK(!cpParallelPerfect(64, 60, 65, 62));      // into a fifth from a third: not parallel
    CHECK(cpHiddenPerfect(64, 60, 69, 62));         // similar motion into a fifth, upper voice leaps
    CHECK(!cpHiddenPerfect(68, 60, 69, 62));        // upper voice by step
    CHECK(!cpHiddenPerfect(64, 60, 67, 57));        // contrary
}

TEST_CASE("counterpoint: strict first species against a random cantus") {
    int notes = 0, bad = 0, parallels = 0, crossings = 0, leaps = 0;
    for (int seed = 1; seed <= 12; ++seed) {
        auto ns = allOnsets(cpScene(R"({ "source": "cf", "strictness": "strict" })", "", nullptr, seed), 32 * kBar);
        auto ps = pairsOf(ns, 0, 1);
        CHECK(ps.size() >= 60u);
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const Pair& p = ps[i];
            ++notes;
            CHECK(p.strong);
            CHECK(p.line >= 50 && p.line <= 74);
            CHECK(inDorianD(p.line));
            bad += cpDissonant(p.line, p.src, true);
            crossings += p.line < p.src;
            if (i) {
                parallels += cpParallelPerfect(ps[i - 1].line, ps[i - 1].src, p.line, p.src);
                const int m = std::abs(p.line - ps[i - 1].line);
                leaps += m > 12 || m == 6 || m == 10 || m == 11;
            }
        }
    }
    std::printf("  strict: %d notes, %d dissonant, %d parallel, %d crossings, %d bad leaps\n", notes, bad, parallels, crossings, leaps);
    CHECK(notes > 700);
    CHECK(bad * 100 <= notes);            // only where the rules leave no pitch at all
    CHECK(parallels * 100 <= notes);
    CHECK(crossings * 100 <= notes);
    CHECK(leaps * 100 <= notes);
}

TEST_CASE("counterpoint: strict second species is consonant; third species passes by step") {
    int d2 = 0, n2 = 0;
    for (int seed = 1; seed <= 6; ++seed)
        for (auto& p : pairsOf(allOnsets(cpScene(R"({ "source": "cf", "ratio": 2, "strictness": "strict" })", R"(, "step": "1/4", "gate": 0.9)", nullptr, seed), 24 * kBar), 0, 1)) {
            ++n2; d2 += cpDissonant(p.line, p.src, true);
        }
    std::printf("  strict second species: %d notes, %d dissonant\n", n2, d2);
    CHECK(n2 > 500);
    CHECK(d2 * 100 <= n2);
    int weakDiss = 0, strongDiss = 0, unprepared = 0, n = 0;
    for (int seed = 1; seed <= 8; ++seed) {
        auto ns = allOnsets(cpScene(R"({ "source": "cf", "ratio": 4, "strictness": "strict" })", R"(, "step": "1/8", "gate": 0.9)", nullptr, seed), 24 * kBar);
        auto ps = pairsOf(ns, 0, 1);
        for (std::size_t i = 1; i + 1 < ps.size(); ++i) {
            ++n;
            const bool d = cpDissonant(ps[i].line, ps[i].src, true);
            if (!d) continue;
            if (ps[i].strong) { ++strongDiss; continue; }
            ++weakDiss;
            const int in = ps[i].line - ps[i - 1].line, out = ps[i + 1].line - ps[i].line;
            if (std::abs(in) < 1 || std::abs(in) > 2 || std::abs(out) < 1 || std::abs(out) > 2) ++unprepared;
        }
    }
    std::printf("  third species: %d notes, %d weak dissonances, %d strong, %d not by step\n", n, weakDiss, strongDiss, unprepared);
    CHECK(weakDiss > 0);                   // passing tones do occur
    CHECK(strongDiss * 100 <= n);
    CHECK(unprepared * 20 <= weakDiss + 1);
}

TEST_CASE("counterpoint: loose and free admit more dissonance; choice 0 is deterministic and seed-independent") {
    auto count = [&](const char* s) {
        int d = 0, n = 0;
        for (int seed = 1; seed <= 6; ++seed) {
            auto ps = pairsOf(allOnsets(cpScene(std::string(R"({ "source": "cf", "strictness": ")") + s + "\" }", "", nullptr, seed), 24 * kBar), 0, 1);
            for (auto& p : ps) { ++n; d += cpDissonant(p.line, p.src, true); }
        }
        return n ? 1000 * d / n : 0;
    };
    const int st = count("strict"), mo = count("moderate"), lo = count("loose"), fr = count("free");
    std::printf("  dissonance per mille: strict %d moderate %d loose %d free %d\n", st, mo, lo, fr);
    CHECK(st <= mo); CHECK(mo < lo); CHECK(lo < fr);
    auto a = allOnsets(cpScene(R"({ "source": "cf", "choice": 0 })", "", nullptr, 3), 16 * kBar);
    auto b = allOnsets(cpScene(R"({ "source": "cf", "choice": 0 })", "", nullptr, 3), 16 * kBar);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) CHECK_EQ(a[i].pitch, b[i].pitch);
    // with a fixed cantus, choice 0 gives the same line under any seed
    const char* fixed = R"({ "id": "cf", "engine": "steps", "step": "1/2", "register": "D3", "pattern": { "pitch": [0, 2, 1, 0, 3, 2, 4, 3, 2, 1, 0], "rhythm": "x" } })";
    auto c1 = pairsOf(allOnsets(cpScene(R"({ "source": "cf", "choice": 0 })", "", fixed, 1), 8 * kBar), 0, 1);
    auto c2 = pairsOf(allOnsets(cpScene(R"({ "source": "cf", "choice": 0 })", "", fixed, 99), 8 * kBar), 0, 1);
    REQUIRE(c1.size() == c2.size());
    for (std::size_t i = 0; i < c1.size(); ++i) CHECK_EQ(c1[i].line, c2[i].line);
    CHECK(c1[0].line % 12 == 9 || c1[0].line % 12 == 2);   // opens on a perfect consonance (phrase start)
}

TEST_CASE("counterpoint: below the source, its own rhythm, and against two voices") {
    const char* high = R"({ "id": "cf", "engine": "turing", "step": "1/2", "register": "D5", "range": ["A4", "D5"], "turing": { "length": 12, "knob": 0.0 } })";
    auto below = pairsOf(allOnsets(cpScene(R"({ "source": "cf", "strictness": "strict" })", R"(, "register": "D3", "range": ["D3", "A4"])", high, 4), 16 * kBar), 0, 1);
    REQUIRE(!below.empty());
    int under = 0; for (auto& p : below) under += p.line <= p.src;
    CHECK(under * 100 >= static_cast<int>(below.size()) * 99);
    // own rhythm: quarter-note steps with a written rhythm, pitches chosen against the cantus
    auto own = allOnsets(cpScene(R"({ "source": "cf", "rhythm": "own", "strictness": "strict" })", R"(, "step": "1/4", "pattern": { "rhythm": "x.xx" })", nullptr, 2), 8 * kBar);
    int k = 0;
    for (auto& n : own) if (n.voice == 1) { CHECK(n.on % kQuarter == 0); CHECK((n.on / kQuarter) % 4 != 1); ++k; }
    CHECK_EQ(k, 24);
    // two sources: consonant against both
    const std::string two = R"({ "tonic": "C", "scale": "major", "tempo": 90, "voices": [
        { "id": "b", "engine": "turing", "step": "1/2", "register": "C3", "range": ["C3", "G3"], "turing": { "length": 8, "knob": 0.0 } },
        { "id": "m", "engine": "counterpoint", "step": "1/2", "register": "C4", "range": ["A3", "C5"], "channel": 2, "counterpoint": { "source": "b", "strictness": "strict" } },
        { "id": "t", "engine": "counterpoint", "step": "1/2", "register": "C5", "range": ["E4", "G5"], "channel": 3, "counterpoint": { "sources": ["m", "b"], "strictness": "strict" } } ] })";
    auto ns = allOnsets(two, 24 * kBar);
    std::map<MusicalTime, std::array<int, 3>> chord;
    for (auto& n : ns) { auto& c = chord.try_emplace(n.on, std::array<int, 3>{-1, -1, -1}).first->second; c[static_cast<std::size_t>(n.voice)] = n.pitch; }
    int ok = 0, all = 0;
    for (auto& [t, c] : chord) {
        if (c[0] < 0 || c[1] < 0 || c[2] < 0) continue;
        ++all;
        ok += !cpDissonant(c[2], c[0], true) && !cpDissonant(c[2], c[1], false) && c[2] > c[1];
    }
    CHECK(all >= 40);
    CHECK(ok * 100 >= all * 95);
}

TEST_CASE("counterpoint: against everyone playing, as the ensemble writes it (a source and other lines)") {
    // The ensemble's counter-line follows the melody and, with "Everyone", is also written against a second line
    // ("sources"; an empty list is its source alone). Against the second line it clashes less.
    auto clashes = [](const char* others, int& all) {
        const std::string s = std::string(R"({ "tonic": "A", "scale": "aeolian", "tempo": 90, "voices": [
            { "id": "phrase", "engine": "turing", "step": "1/2", "register": "A4", "range": ["E4", "A5"], "turing": { "length": 12, "knob": 0.2 } },
            { "id": "p2", "engine": "turing", "step": "1/2", "register": "A3", "range": ["C3", "A4"], "channel": 2, "turing": { "length": 7, "knob": 0.4 } },
            { "id": "p3", "engine": "counterpoint", "step": "1/4", "register": "A3", "range": ["C3", "E4"], "channel": 3,
              "counterpoint": { "source": "phrase", "sources": )") + others + R"(, "position": "below", "strictness": "moderate" } } ] })";
        std::map<MusicalTime, std::array<int, 3>> at;
        for (auto& n : allOnsets(s, 32 * kBar)) at.try_emplace(n.on, std::array<int, 3>{-1, -1, -1}).first->second[static_cast<std::size_t>(n.voice)] = n.pitch;
        int bad = 0; all = 0;
        for (auto& [t, c] : at) {
            if (c[1] < 0 || c[2] < 0) continue;
            ++all;
            bad += cpDissonant(std::max(c[1], c[2]), std::min(c[1], c[2]), true);
        }
        return bad;
    };
    int n1 = 0, n2 = 0;
    const int alone = clashes("[]", n1), everyone = clashes(R"(["p2"])", n2);
    REQUIRE(n1 >= 40);
    REQUIRE(n2 >= 40);
    CHECK(everyone * n1 * 2 <= alone * n2);                 // at most half as many clashes with the second line
    CHECK(everyone * 100 <= n2 * 15);
}

TEST_CASE("counterpoint: follows a harmony's chord tones; save and resume; scene errors") {
    const std::string h = R"({ "tonic": "C", "scale": "major", "tempo": 100, "harmony": { "progression": ["I", "vi", "IV", "V"], "rhythm": "1 bars" }, "voices": [
        { "id": "cf", "engine": "turing", "step": "1/4", "register": "C3", "range": ["C3", "C4"], "turing": { "length": 8, "knob": 0.3 } },
        { "id": "cp", "engine": "counterpoint", "step": "1/4", "register": "G4", "range": ["C4", "C6"], "channel": 2, "counterpoint": { "source": "cf", "chordTones": 4 } } ] })";
    SceneConfig sc = parse(h); Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    int hit = 0, n = 0;
    static OutBuffer buf;
    for (MusicalTime x = 0; x < 32 * kBar;) {
        x += noteValue(1, 96); buf.clear(); e.render(x, buf);
        for (auto& ev : buf) if ((ev.status & 0xF0) == 0x90 && ev.d2 > 0 && ev.voice == 1) { ++n; hit += chordPitchClasses(e.harmony()).has(ev.d1); }
    }
    CHECK(n > 100);
    CHECK(hit * 10 >= n * 7);
    CHECK(resumeMatches(h, 7 * kBar + kQuarter / 2 + 3, 30 * kBar));
    CHECK(resumeMatches(cpScene(R"({ "source": "cf", "ratio": 3 })", R"(, "step": "1/8")"), 5 * kBar + 11, 24 * kBar));
    CHECK(resumeMatches(cpScene(R"({ "source": "cf", "rhythm": "own" })", R"(, "step": "1/8")"), 5 * kBar + 11, 24 * kBar));
    CHECK(!loads(cpScene(R"({ "source": "nobody" })"), &err)); CHECK(err.find("nobody") != std::string::npos);
    CHECK(!loads(cpScene(R"({ "source": "cp" })"), &err));
    CHECK(!loads(cpScene(R"({ "source": "cf", "strictness": "medium" })"), &err));
    CHECK(!loads(cpScene(R"({ "source": "cf", "ratio": 9 })"), &err));
    CHECK(!loads(cpScene(R"({ "rhythm": "own" })"), &err));
    CHECK(!loads(cpScene(R"({ "source": "cf", "position": "beside" })"), &err));
}

// =========================================================================== extended tintinnabuli
TEST_CASE("extended tintinnabuli: the T-voice can take its pitches from the current chord, in random positions") {
    const std::string s = R"({ "tonic": "C", "scale": "major", "tempo": 100, "harmony": { "progression": ["I", "vi", "IV", "V7"], "rhythm": "1 bars" }, "voices": [
        { "id": "m", "engine": "steps", "step": "1/4", "register": "C4", "chordFollow": "none", "pattern": { "pitch": [0, 1, 2, 3, 4, 3, 2, 1], "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "tintinnabuli": { "source": "m", "extended": true, "triad": "chord", "positions": [1, -1, 2, -2], "order": "random" } } ] })";
    SceneConfig sc = parse(s); Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    static OutBuffer buf;
    int n = 0, inChord = 0;
    std::set<int> rel;     // T relative to M
    int lastM = -1;
    for (MusicalTime x = 0; x < 16 * kBar;) {
        x += noteValue(1, 96); buf.clear(); e.render(x, buf);
        for (auto& ev : buf) {
            if ((ev.status & 0xF0) != 0x90 || ev.d2 == 0) continue;
            if (ev.voice == 0) lastM = ev.d1;
            else { ++n; inChord += chordPitchClasses(e.harmony()).has(ev.d1); if (lastM >= 0) rel.insert(ev.d1 > lastM ? 1 : -1); }
        }
    }
    CHECK(n >= 60);
    CHECK_EQ(inChord, n);
    CHECK_EQ(rel.size(), 2u);              // both superior and inferior positions occur
    CHECK(resumeMatches(s, 5 * kBar + 13, 20 * kBar));
    CHECK(!loads(R"({ "voices": [ { "id": "m", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "triad": "chord" } } ] })", &err));
    CHECK(!loads(R"({ "voices": [ { "id": "m", "engine": "steps", "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "order": "random" } } ] })", &err));
}

TEST_CASE("counterpoint: the opening consonance applies to the piece, every cycle, or nowhere") {
    const char* fixed = R"({ "id": "cf", "engine": "steps", "step": "1/2", "register": "D3", "pattern": { "pitch": [0, 2, 1, 0, 3, 2, 4], "rhythm": "x" } })";
    auto perfectAtCycles = [&](const char* opening) {
        int perfect = 0, starts = 0;
        for (int seed = 1; seed <= 10; ++seed) {
            auto ps = pairsOf(allOnsets(cpScene(std::string(R"({ "source": "cf", "opening": ")") + opening + "\" }", "", fixed, seed), 28 * kBar), 0, 1);
            for (std::size_t i = 0; i < ps.size(); i += 7) {
                ++starts;
                const int d = std::abs(ps[i].line - ps[i].src) % 12;
                perfect += d == 0 || d == 7;
            }
            const int d0 = std::abs(ps[0].line - ps[0].src) % 12;
            if (std::string(opening) != "none") CHECK(d0 == 0 || d0 == 7);
        }
        return 1000 * perfect / starts;
    };
    const int cyc = perfectAtCycles("cycle"), comp = perfectAtCycles("composition");
    perfectAtCycles("none");
    std::printf("  perfect consonance at cycle starts: cycle %d, composition %d per mille\n", cyc, comp);
    CHECK_EQ(cyc, 1000);
    CHECK(comp < 900);
    std::string err;
    CHECK(!loads(cpScene(R"({ "source": "cf", "opening": "always" })"), &err));
}

// =========================================================================== following, globally and per voice
TEST_CASE("following: root by default; key-only, fixed and per-voice choices; scene-wide default; live switch") {
    const std::string voices = R"({ "id": "root", "engine": "steps", "step": "1/4", "register": "C4", "range": ["C3", "C6"], "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "key", "engine": "steps", "step": "1/4", "register": "C4", "range": ["C3", "C6"], "chordFollow": "key", "channel": 2, "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "fixed", "engine": "steps", "step": "1/4", "register": "C4", "range": ["C3", "C6"], "chordFollow": "fixed", "channel": 3, "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "pedal", "engine": "drone", "register": "C2", "chordFollow": "fixed", "channel": 4, "drone": { "mode": "tonic" } })";
    const std::string s = scene(R"({ "progression": ["I", "IV"], "rhythm": "1 bars" })", voices);
    SceneConfig sc = parse(s); Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    static OutBuffer buf;
    std::map<int, std::vector<int>> by;   // voice → onsets' pitches
    auto run = [&](MusicalTime end) {
        for (MusicalTime x = e.now(); x < end;) {
            x = std::min(end, x + noteValue(1, 96)); buf.clear(); e.render(x, buf);
            for (auto& ev : buf) if ((ev.status & 0xF0) == 0x90 && ev.d2 > 0) by[ev.voice].push_back(ev.d1);
        }
    };
    run(2 * kBar - kQuarter / 2);
    CHECK_EQ(by[0].front(), 60); CHECK_EQ(by[0].back(), 65);      // follows the root to IV
    CHECK_EQ(by[1].back(), 60);                                    // key only: stays on C
    CHECK_EQ(by[2].back(), 60);
    e.apply(cmdSetKey(2, ScaleLibrary::builtin().indexOf("major"), HarmonyQuantize::Bar), buf);
    by.clear();
    run(3 * kBar - kQuarter / 2);                                  // bar 3: I of D
    CHECK_EQ(by[0].back(), 62); CHECK_EQ(by[1].back(), 62);
    CHECK_EQ(by[2].back(), 60);                                    // fixed: its own tonal centre
    REQUIRE(by[3].size() <= 1u);
    // the pedal drone never moved: one note, still sounding
    e.apply(cmdChordFollow(2, ChordFollow::Root), buf);
    by.clear();
    run(4 * kBar - kQuarter / 2);                                  // IV of D: G
    CHECK_EQ(by[2].back(), 67);
    // a scene-wide default of "key", one voice choosing the root
    std::string k = s; k.insert(1, R"( "chordFollow": "key", )");
    {   const std::string from = R"("chordFollow": "key", "channel": 2)";
        const std::size_t at = k.find(from);
        REQUIRE(at != std::string::npos);
        k.replace(at, from.size(), R"("chordFollow": "root", "channel": 2)"); }
    REQUIRE(loads(k, &err));
    auto on = onsets(k, 0, 2 * kBar);
    REQUIRE(!on.empty());
    CHECK_EQ(on.back().pitch, 60);                                 // the first voice now follows the key only
    auto on2 = onsets(k, 1, 2 * kBar);
    REQUIRE(!on2.empty());
    CHECK_EQ(on2.back().pitch, 65);
    CHECK(!loads(scene(R"({ "progression": ["I"] })", R"({ "id": "x", "engine": "steps", "chordFollow": "sideways", "pattern": { "pitch": [0], "rhythm": "x" } })"), &err));
}

// =========================================================================== live harmony
namespace {
struct Live {
    Engine e;
    OutBuffer buf;
    explicit Live(const std::string& s) { SceneConfig sc = parse(s); std::string err; if (!e.prepare(sc, &err)) std::printf("  prepare: %s\n", err.c_str()); }
    void to(MusicalTime t) { while (e.now() < t) { buf.clear(); e.render(std::min(t, e.now() + noteValue(1, 96)), buf); } }
    int rootAt(MusicalTime t) { to(t + 1); return chordRootPitchClass(e.harmony()); }
    void cmd(const Command& c) { e.apply(c, buf); }
};
const char* kProg = R"({ "progression": ["I", "IV", "V", "vi"], "rhythm": "4 bars" })";
} // namespace

TEST_CASE("live harmony: advance and select, at once or at the next beat, bar, chord change or phrase") {
    {   Live l(scene(kProg));
        l.to(kBar / 2);
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Bar));
        CHECK_EQ(l.rootAt(kBar - 1), 0);
        CHECK_EQ(l.rootAt(kBar), 5);                                // IV at the bar line
        CHECK_EQ(l.rootAt(5 * kBar - 1), 5);                        // and it lasts its full four bars
        CHECK_EQ(l.rootAt(5 * kBar), 7);
    }
    {   Live l(scene(kProg));
        l.to(kQuarter + 5);
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Now));
        CHECK_EQ(l.rootAt(kQuarter + 5), 5);
        Command c; REQUIRE(cmdHarmonySelect("bVII", HarmonyQuantize::Beat, c));
        l.cmd(c);
        CHECK_EQ(l.rootAt(2 * kQuarter - 1), 5);
        CHECK_EQ(l.rootAt(2 * kQuarter), 10);                       // B♭ on the next beat
    }
    {   Live l(scene(kProg));                                        // replace the scheduled change
        l.to(kBar);
        Command c; REQUIRE(cmdHarmonySelect("ii7", HarmonyQuantize::Chord, c));
        l.cmd(c);
        CHECK_EQ(l.rootAt(4 * kBar - 1), 0);
        CHECK_EQ(l.rootAt(4 * kBar), 2);
        CHECK_EQ(chordPitchClasses(l.e.harmony()).count(), 4);
        CHECK_EQ(l.rootAt(8 * kBar), 7);                            // the progression continues: V
    }
    {   Live l(scene(R"({ "progression": ["I", "IV"], "rhythm": "16 bars", "phrase": 4 })"));
        l.to(kBar + 3);
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Phrase));
        CHECK_EQ(l.rootAt(4 * kBar - 1), 0);
        CHECK_EQ(l.rootAt(4 * kBar), 5);
    }
    Command bad;
    CHECK(!cmdHarmonySelect("Q7", HarmonyQuantize::Now, bad));
}

TEST_CASE("live harmony: hold, resume, resolve, rate and tension") {
    {   Live l(scene(kProg));
        l.to(kBar);
        l.cmd(cmdHarmonyHold(HarmonyQuantize::Now));
        CHECK_EQ(l.rootAt(12 * kBar), 0);                           // held through three scheduled changes
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Now));             // a manual change while held
        CHECK_EQ(l.rootAt(12 * kBar + 1), 5);
        CHECK_EQ(l.rootAt(20 * kBar), 5);
        l.cmd(cmdHarmonyResume(HarmonyQuantize::Bar));              // the chord has lasted long enough: moves at the bar
        CHECK_EQ(l.rootAt(21 * kBar - 1), 5);
        CHECK_EQ(l.rootAt(21 * kBar), 7);
        CHECK_EQ(l.rootAt(25 * kBar), 9);
    }
    {   Live l(scene(kProg));
        l.to(kQuarter);
        l.cmd(cmdHarmonyResolve(HarmonyQuantize::Bar));
        CHECK_EQ(l.rootAt(kBar), 7);
        CHECK(chordPitchClasses(l.e.harmony()) == pcsOf({7, 11, 2, 5}));   // V7
        CHECK_EQ(l.rootAt(5 * kBar), 0);                            // then I
        CHECK_EQ(l.rootAt(9 * kBar), 5);                            // and the progression carries on
        l.to(10 * kBar);
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Now));             // now on V
        l.cmd(cmdHarmonyResolve(HarmonyQuantize::Beat));
        CHECK_EQ(l.rootAt(10 * kBar + kQuarter), 0);                // straight to I from the dominant
    }
    {   Live l(scene(kProg));
        l.cmd(cmdHarmonyRate(2.0));
        CHECK_EQ(l.rootAt(4 * kBar), 5);                            // the first chord was already scheduled
        CHECK_EQ(l.rootAt(6 * kBar), 7);                            // then every two bars
        CHECK_EQ(l.rootAt(8 * kBar), 9);
        l.cmd(cmdHarmonyRate(0.5));
        CHECK_EQ(l.rootAt(10 * kBar), 0);
        CHECK_EQ(l.rootAt(17 * kBar), 0);                           // now eight bars
        CHECK_EQ(l.rootAt(18 * kBar), 5);
    }
    auto stableShare = [&](double t, int* sevenths) {
        Live l(scene(R"({ "mode": "weighted", "rhythm": "1 bars" })"));
        l.cmd(cmdHarmonyTension(t));
        int stable = 0; *sevenths = 0;
        for (int b = 1; b <= 300; ++b) {
            const int r = l.rootAt(b * kBar);
            stable += r == 0 || r == 5 || r == 7;
            *sevenths += chordPitchClasses(l.e.harmony()).count() == 4;
        }
        return stable;
    };
    int s0, s1;
    const int calm = stableShare(0.0, &s0), tense = stableShare(1.0, &s1);
    std::printf("  I/IV/V in 300 bars: resolution %d, tension %d; sevenths %d, %d\n", calm, tense, s0, s1);
    CHECK(calm > tense + 60);
    CHECK_EQ(s0, 0); CHECK_EQ(s1, 300);
}

TEST_CASE("live harmony: works without a timeline, and survives save and resume with actions waiting") {
    {   Live l(scene(R"({ "mode": "static" })"));
        Command c; REQUIRE(cmdHarmonySelect("vi", HarmonyQuantize::Bar, c));
        l.to(kQuarter);
        l.cmd(c);
        CHECK_EQ(l.rootAt(kBar), 9);
        l.cmd(cmdHarmonyAdvance(HarmonyQuantize::Now));            // back to the static tonic
        CHECK_EQ(l.rootAt(kBar + 1), 0);
    }
    const std::string s = scene(R"({ "mode": "weighted", "rhythm": ["1 bars", "3 beats"] })",
        R"({ "id": "c", "engine": "chords", "step": "1/8", "register": "C4", "chords": { "voices": 4 } },
           { "id": "t", "engine": "turing", "step": "1/8", "register": "C5", "channel": 2, "chordFollow": "tones", "turing": { "length": 8, "knob": 0.5 } })");
    auto script = [&](Engine& e, OutBuffer& b, MusicalTime t) {      // the same commands at the same times
        if (t == 2 * kBar) { e.apply(cmdHarmonyTension(0.8), b); e.apply(cmdHarmonyRate(1.5), b); }
        if (t == 3 * kBar + kQuarter) { Command c; cmdHarmonySelect("bVI", HarmonyQuantize::Phrase, c); e.apply(c, b); e.apply(cmdHarmonyHold(HarmonyQuantize::Phrase), b); }
        if (t == 3 * kBar + 2 * kQuarter) e.apply(cmdChordFollow(1, ChordFollow::Fixed), b);
        if (t == 11 * kBar) e.apply(cmdHarmonyResume(HarmonyQuantize::Bar), b);
        if (t == 11 * kBar + kQuarter) e.apply(cmdHarmonyResolve(HarmonyQuantize::Chord), b);
    };
    auto runFrom = [&](Engine& e, MusicalTime from, MusicalTime end, std::vector<OutEvent>& outv) {
        OutBuffer b;
        for (MusicalTime t = from; t < end; t += kQuarter / 4) { script(e, b, t); b.clear(); e.render(t + kQuarter / 4, b); outv.insert(outv.end(), b.begin(), b.end()); }
    };
    SceneConfig sc = parse(s);
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    std::vector<OutEvent> head, tail, tail2;
    const MusicalTime mid = 3 * kBar + 3 * kQuarter;                 // actions are waiting for the phrase
    runFrom(a, 0, mid, head);
    REQUIRE(a.pendingHarmonyActions() == 2u);
    Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
    runFrom(a, mid, 24 * kBar, tail);
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, re, &err));
    runFrom(b, mid, 24 * kBar, tail2);
    CHECK(!tail.empty());
    CHECK(tail == tail2);
}
