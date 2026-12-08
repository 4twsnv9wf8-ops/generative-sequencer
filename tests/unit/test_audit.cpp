// Regressions found in the December 2026 audit: each case is a defect that was there, with the input that showed it.
#include <algorithm>
#include <cmath>
#include "genseq/counterpoint.hpp"
#include "genseq/engine.hpp"
#include "genseq/harmony.hpp"
#include "genseq/host.hpp"
#include "genseq/phrase.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parse(const std::string& text) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96));
        buf.clear();
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
std::vector<std::pair<MusicalTime, int>> ons(const std::vector<OutEvent>& all) {
    std::vector<std::pair<MusicalTime, int>> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0) out.push_back({x.time, (x.status & 15) * 128 + x.d1});
    return out;
}
const char* kA = R"({ "seed": 3, "tempo": 120, "voices": [
    { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } } ] })";
const char* kB = R"({ "seed": 4, "tempo": 120, "voices": [
    { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "register": "C3", "pattern": { "pitch": [4, 0], "rhythm": "x." } } ] })";
} // namespace

TEST_CASE("audit: Stop during a transition completes it; the next Play starts the new scene from its start") {
    const SceneConfig A = parse(kA), B = parse(kB);
    std::string err;
    Engine fresh; REQUIRE(fresh.prepare(B, &err));
    fresh.start();
    const auto want = ons(renderTo(fresh, 8 * kBar));

    Engine e; REQUIRE(e.prepare(A, &err));
    e.start();
    renderTo(e, kBar + kQuarter);
    TransitionConfig tc; tc.bars = 4;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    renderTo(e, 4 * kBar);                        // half way through: phase 2 or 3
    CHECK(e.transitionPhase() != 0);
    out.clear();
    e.stop(out);
    CHECK(e.transitionPhase() == 0);
    CHECK(e.scene().voices.size() == 1 && e.scene().voices[0].id == "b");
    const uint32_t adopted = e.adoptions();
    e.start();
    const auto got = ons(renderTo(e, 8 * kBar));
    CHECK(e.adoptions() == adopted);              // nothing left armed from the earlier run
    CHECK(got == want);
}

TEST_CASE("audit: a transition armed after Stop (its command arriving late) is completed by Play, not at a stale bar") {
    const SceneConfig A = parse(kA), B = parse(kB);
    std::string err;
    Engine e; REQUIRE(e.prepare(A, &err));
    e.start();
    renderTo(e, 6 * kBar);
    TransitionConfig tc; tc.bars = 2;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.stop(out);
    e.apply(cmdBeginTransition(), out);           // the command drained after the stop
    CHECK(e.transitionPhase() == 1);
    e.start();
    CHECK(e.transitionPhase() == 0);
    CHECK(e.scene().voices[0].id == "b");
    const uint32_t adopted = e.adoptions();
    renderTo(e, 12 * kBar);
    CHECK(e.adoptions() == adopted);
}

TEST_CASE("audit: a saved state with any number changed loads or is refused, never out of bounds") {
    const char* scene = R"({ "seed": 5, "tempo": 110, "harmony": { "mode": "progression", "progression": ["I", "IV", "V"], "bars": 1 }, "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4, 5], "rhythm": "x.xx" },
          "mutation": { "every": "cycle", "probability": 0.5 } },
        { "id": "d", "engine": "drone", "channel": 2, "register": "C2", "drone": { "mode": "chord" } },
        { "id": "t", "engine": "turing", "channel": 3, "step": "1/16", "register": "C5" } ] })";
    const SceneConfig sc = parse(scene);
    std::string err;
    Engine e; REQUIRE(e.prepare(sc, &err));
    e.start();
    renderTo(e, 3 * kBar + kQuarter);
    const std::string text = saveRuntimeState(e).dump(0);
    // every number in the text, by position
    std::vector<std::pair<std::size_t, std::size_t>> nums;
    for (std::size_t i = 0; i < text.size();) {
        const bool start = (text[i] == '-' || (text[i] >= '0' && text[i] <= '9')) && (i == 0 || text[i - 1] == '[' || text[i - 1] == ',' || text[i - 1] == ':' || text[i - 1] == ' ');
        if (!start) { ++i; continue; }
        std::size_t j = i + 1;
        while (j < text.size() && ((text[j] >= '0' && text[j] <= '9') || text[j] == '.' || text[j] == 'e' || text[j] == 'E' || text[j] == '-' || text[j] == '+')) ++j;
        nums.push_back({i, j - i});
        i = j;
    }
    REQUIRE(nums.size() > 50);
    const char* bad[] = {"-1", "2000", "300", "128", "99999999999", "-99999999999", "1e300", "-1e300", "0", "65535"};
    Rng rng(7, 1);
    int loaded = 0, refused = 0;
    static OutBuffer out;
    for (int k = 0; k < 600; ++k) {
        std::string t = text;
        for (int m = 0; m < 3; ++m) {                // three numbers at once
            const auto [at, len] = nums[static_cast<std::size_t>(rng.below(static_cast<uint32_t>(nums.size())))];
            if (at + len > t.size()) continue;
            t.replace(at, len, std::string(bad[rng.below(10)]).append(len > 2 ? len - 2 : 0, ' '));   // keep later positions near
        }
        Json j;
        if (!Json::parse(t, j, &err)) { ++refused; continue; }
        Engine f; REQUIRE(f.prepare(sc, &err));
        if (!loadRuntimeState(f, j, &err)) { ++refused; continue; }
        CHECK(j.dump(0) == text);                     // only an unchanged state loads (a number replaced by itself)
        ++loaded;
        out.clear();
        const MusicalTime from = f.now();
        for (MusicalTime x = from; x < from + 2 * kBar;) { x += kQuarter / 4; out.clear(); f.render(x, out); }
    }
    CHECK(loaded + refused == 600);
    std::printf("  %d loaded, %d refused\n", loaded, refused);
    // the state as saved loads, and so does one saved before states carried a checksum
    Json j; REQUIRE(Json::parse(text, j, &err));
    Engine f; REQUIRE(f.prepare(sc, &err));
    CHECK(loadRuntimeState(f, j, &err));
    Json older = Json::object();
    for (const auto& [k, v] : j.members()) if (k != "check") older.set(k, v);
    Engine g; REQUIRE(g.prepare(sc, &err));
    CHECK(loadRuntimeState(g, older, &err));
}

TEST_CASE("audit: JSON numbers and escapes are read strictly; a large object parses in linear time") {
    Json j; std::string err;
    for (const char* bad : {"-", "+1", ".5", "1.", "1e", "1-2", "1e999", "\"\\uZZZZ\"", "\"\\ud800\"", "\"\\q\"", "\"\\u0000\""})
        CHECK(!Json::parse(bad, j, &err));
    REQUIRE(Json::parse("[99999999999999999999, -0.5e2, 1E3]", j, &err));
    CHECK(j[0].isNumber() && !j[0].isInt());          // too large for an integer: a number
    CHECK(j[1].asDouble() == -50.0 && j[2].asDouble() == 1000.0);
    CHECK(j[7].isNull());                             // past the end: null
    REQUIRE(Json::parse("\"\\ud83d\\ude00\"", j, &err));
    CHECK(j.asString() == "\xF0\x9F\x98\x80");         // a surrogate pair is one code point
    CHECK(Json::number(1e300 * 1e300).dump() == "null");
    CHECK(Json::number(1e300).asInt() == INT64_MAX);
    std::string big = "{";
    for (int i = 0; i < 60000; ++i) big += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":" + std::to_string(i);
    big += ",\"k5\":-1}";
    REQUIRE(Json::parse(big, j, &err));
    CHECK(j.size() == 60000 && j.get("k5")->asInt() == -1);   // a repeated key: the last one wins
}

TEST_CASE("audit: a host jump far into the song catches up a bounded stretch per block, then plays what the song has there") {
    struct Note { double beat; uint8_t ch, note; };
    static std::vector<Note> got;
    static double blockBeat = 0, beatsPerSample = 0;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i)
            if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
                got.push_back({blockBeat + static_cast<double>(ev[i].host_ns) * beatsPerSample, static_cast<uint8_t>(ev[i].bytes[0] & 15), ev[i].bytes[1]});
    };
    const char* scene = R"({ "seed": 9, "tempo": 120, "voices": [
        { "id": "a", "engine": "turing", "channel": 1, "step": "1/16", "register": "C4" },
        { "id": "b", "engine": "euclidean", "channel": 2, "step": "1/16", "register": "C3", "euclid": { "steps": 13, "pulses": 5 } } ] })";
    auto session = [&](double fromBeat, double toBeat, int* silentBlocks) {
        got.clear();
        char err[256];
        gs_host* h = gs_host_create();
        CHECK(gs_host_load_json(h, scene, err, 256) == 1);
        gs_block b{}; b.sample_rate = 48000; b.frames = 128; b.has_beat = 1; b.bpm = 120; b.playing = 1;
        beatsPerSample = 120.0 / 60 / 48000;
        double beat = fromBeat;
        int silent = 0;
        for (int64_t sample = 0; beat < toBeat; sample += b.frames) {
            b.sample_time = sample; b.beat = beat; blockBeat = beat;
            const std::size_t before = got.size();
            gs_host_process_block(h, &b, sink, nullptr);
            if (got.empty() && got.size() == before) ++silent;
            beat += b.frames * beatsPerSample;
        }
        gs_host_destroy(h);
        if (silentBlocks) *silentBlocks = silent;
        return got;
    };
    int silent = 0;
    const std::vector<Note> whole = session(0, 1300, nullptr), later = session(1200.3, 1300, &silent);
    CHECK(silent >= 1200 / 64);                       // the catch-up is spread over blocks…
    CHECK(silent <= 1200 / 64 + 48);                  // …and is heard by the next sixteenth after it arrives (47 blocks)
    REQUIRE(later.size() > 100);
    std::size_t i0 = 0;
    while (i0 < whole.size() && whole[i0].beat < later[0].beat - 1e-6) ++i0;
    std::size_t same = 0, compared = 0;
    for (std::size_t j = 0; j < later.size() && i0 + j < whole.size() && later[j].beat < 1299; ++j) {
        ++compared;
        const Note& a = whole[i0 + j];
        if (std::abs(a.beat - later[j].beat) < 1e-3 && a.ch == later[j].ch && a.note == later[j].note) ++same;
    }
    CHECK(compared > 100);
    CHECK_EQ(same, compared);
}

// ---------------------------------------------------------------------------- wrong music

TEST_CASE("audit: a chord on any degree of a scale of up to sixteen notes keeps its degree when sent as a command") {
    for (int deg = 0; deg < 12; ++deg)
        for (int acc = -2; acc <= 2; ++acc) {
            ChordSymbol c; c.degree = static_cast<int8_t>(deg); c.accidental = static_cast<int8_t>(acc);
            c.caseGiven = true; c.upper = deg % 2; c.mark = static_cast<uint8_t>(deg % 4); c.maj7 = acc > 0;
            c.shape = ChordShape::Seventh; c.exact7 = true;
            const ChordSymbol u = unpackChordSymbol(packChordSymbol(c));
            CHECK_EQ(static_cast<int>(u.degree), deg);
            CHECK_EQ(static_cast<int>(u.accidental), acc);
            CHECK(u.caseGiven == c.caseGiven && u.upper == c.upper && u.mark == c.mark && u.maj7 == c.maj7 && u.exact7 && u.shape == ChordShape::Seventh);
        }
    // a value written in the first layout (states saved before) reads as it did: bVII7 with its seventh exact
    const int32_t old = 6 | (1 << 3) | 1 << 6 | 1 << 7 | static_cast<int>(ChordShape::Seventh) << 11 | 1 << 15;
    const ChordSymbol o = unpackChordSymbol(old);
    CHECK(o.degree == 6 && o.accidental == -1 && o.caseGiven && o.upper && o.shape == ChordShape::Seventh && o.exact7);
    ChordSymbol s;                                   // at most a double flat or sharp is written
    CHECK(parseChordSymbol("bbVII", s));
    CHECK(!parseChordSymbol("bbbVII", s));
    CHECK(!parseChordSymbol("###I", s));
    // B♭ played in C half–whole diminished is its eighth degree, and sounds as B♭ after the round trip (it was A)
    const HarmonicContext oct = makeContext(0, "half-whole-dim");
    const DetectedChord d = detectChord(PitchClassSet::of({10, 2, 5}), 10, oct);
    CHECK_EQ(static_cast<int>(d.symbol.degree), 7);
    HarmonicContext h = oct;
    applyChordSymbol(h, unpackChordSymbol(packChordSymbol(d.symbol)));
    CHECK_EQ(chordRootPitchClass(h), 10);
    CHECK((chordPitchClasses(h).mask & PitchClassSet::of({10, 2, 5}).mask) == PitchClassSet::of({10, 2, 5}).mask);
}

TEST_CASE("audit: after a chord chosen by hand, generation goes on from the degree it sounds on") {
    const int minor = ScaleLibrary::builtin().indexOf("natural-minor");
    HarmonyConfig cfg; cfg.mode = HarmonyConfig::Mode::Weighted;
    HarmonyState st; st.tonic = 0; st.scaleIndex = minor;
    // A major in C minor: written bbVII (accidentals count from the major scale), sounding on the sixth degree
    const DetectedChord d = detectChord(PitchClassSet::of({9, 1, 4}), 9, makeContext(0, "natural-minor"));
    harmonySelect(cfg, st, d.symbol, false);
    CHECK_EQ(st.root, 5);
    ChordSymbol v; v.degree = 4;                     // a diatonic choice is unchanged: V is the fifth degree
    harmonySelect(cfg, st, v, false);
    CHECK_EQ(st.root, 4);
}

TEST_CASE("audit: Fifths in a scale without seven notes moves by fifths, not by four scale steps") {
    const int penta = ScaleLibrary::builtin().indexOf("major-pentatonic");   // C D E G A
    HarmonyConfig cfg; cfg.mode = HarmonyConfig::Mode::Fifths; cfg.fifthsUp = true;
    HarmonyState st; Rng rng(1, 1);
    harmonyStart(cfg, st, 0, penta, rng);
    st.root = 0;
    std::vector<int> roots;
    for (int k = 0; k < 4; ++k) { harmonyAdvance(cfg, st, rng); roots.push_back(chordRootPitchClass(harmonyContext(cfg, st))); }
    CHECK(roots == std::vector<int>({7, 2, 9, 4}));  // C → G → D → A → E (it was C → A → G → E → D)
    const int major = ScaleLibrary::builtin().indexOf("major");
    harmonyStart(cfg, st, 0, major, rng);            // seven notes: the diatonic cycle, B–F included, as before
    st.root = 0;
    roots.clear();
    for (int k = 0; k < 7; ++k) { harmonyAdvance(cfg, st, rng); roots.push_back(chordRootPitchClass(harmonyContext(cfg, st))); }
    CHECK(roots == std::vector<int>({7, 2, 9, 4, 11, 5, 0}));
}

TEST_CASE("audit: a counterpoint phrase that cannot open on a perfect consonance opens on an imperfect one, not in silence") {
    CpRules r; r.low = 62; r.high = 64; r.strictness = Strictness::Strict;   // D or E above a C: no fifth or octave in reach
    CpState st;
    Rng rng(3, 3);
    const int src[1] = {60};
    const int p = counterpointChoose(r, st, makeContext(0, "major"), src, 1, CpBeat::Inner, true, rng);
    CHECK(p == 64);                                  // the third (the second is a dissonance)
}

TEST_CASE("audit: a transition to a scene with humanised timing makes room for its early notes") {
    const SceneConfig A = parse(kA);
    const SceneConfig B = parse(R"({ "seed": 4, "tempo": 120, "voices": [
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/8", "register": "C3", "pattern": { "pitch": [4, 0], "rhythm": "x" },
          "humanize": { "timing": 20 } } ] })");
    std::string err;
    Engine fresh; REQUIRE(fresh.prepare(B, &err));
    REQUIRE(fresh.outputLatency() > 0);
    Engine e; REQUIRE(e.prepare(A, &err));
    e.start();
    CHECK(e.outputLatency() == 0);
    renderTo(e, kBar);
    TransitionConfig tc; tc.bars = 1;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    renderTo(e, 5 * kBar);
    REQUIRE(e.transitionPhase() == 0);
    CHECK(e.outputLatency() == fresh.outputLatency());
}

TEST_CASE("audit: the note-offs Stop sends carry the voice that played each note") {
    const SceneConfig sc = parse(R"({ "seed": 2, "tempo": 120, "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/1", "register": "C4", "pattern": { "pitch": [0], "rhythm": "x" } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/1", "register": "C3", "pattern": { "pitch": [4], "rhythm": "x" } } ] })");
    std::string err;
    Engine e; REQUIRE(e.prepare(sc, &err));
    e.start();
    const auto played = renderTo(e, kQuarter);
    int on = 0;
    for (const auto& x : played) if ((x.status & 0xF0) == 0x90 && x.d2 > 0) ++on;
    REQUIRE(on == 2);
    static OutBuffer out; out.clear();
    e.stop(out);
    int off = 0;
    for (const auto& x : out)
        if ((x.status & 0xF0) == 0x80 || ((x.status & 0xF0) == 0x90 && x.d2 == 0)) {
            ++off;
            CHECK_EQ(static_cast<int>(x.voice), (x.status & 15) == 0 ? 0 : 1);
        }
    CHECK(off == 2);
}

TEST_CASE("audit: phrases are written in seven degrees; in a scale of another size they play at its nearest note") {
    const auto& lib = ScaleLibrary::builtin();
    CHECK(phraseFrameIndex(lib.indexOf("major-pentatonic")) == lib.indexOf("ionian"));
    CHECK(phraseFrameIndex(lib.indexOf("minor-pentatonic")) == lib.indexOf("aeolian"));
    CHECK(phraseFrameIndex(lib.indexOf("whole-tone")) == lib.indexOf("lydian"));
    CHECK(phraseFrameIndex(lib.indexOf("dorian")) == lib.indexOf("dorian"));
    const HarmonicContext pent = makeContext(0, "major-pentatonic"), major = makeContext(0, "major");
    auto at = [](int d) { PitchRef r; r.degree = static_cast<int16_t>(d); return r; };
    CHECK(realizePhrase(at(0), pent, 60) == 60);
    CHECK(realizePhrase(at(2), pent, 60) == 64);          // the third
    CHECK(realizePhrase(at(4), pent, 60) == 67);          // the fifth (raw, degree 4 of five notes is A)
    CHECK(realizePhrase(at(7), pent, 60) == 72);          // the tonic an octave up (raw, E above it)
    CHECK(realizePhrase(at(-3), pent, 60) == 55);         // the fifth below
    for (int d = -9; d <= 16; ++d) CHECK(realizePhrase(at(d), major, 60) == realizeIn(at(d), major, 60));   // seven: as before
    // the same reading as a degree of the scale, for the scene's motif players: E is degree 2 of five, the C above 5
    const int pi = lib.indexOf("major-pentatonic");
    CHECK(phraseDegreeIn(pi, 2) == 2);
    CHECK(phraseDegreeIn(pi, 4) == 3);
    CHECK(phraseDegreeIn(pi, 7) == 5);
    CHECK(phraseDegreeIn(pi, -3) == -2);
    for (int d = -9; d <= 16; ++d) CHECK(phraseDegreeIn(lib.indexOf("ionian"), d) == d);
    // a take played in the pentatonic comes back in seven degrees: G is degree 4, the C above degree 7
    Phrase a;
    for (int k = 0; k < 2; ++k) { PhraseNote x; x.degree = static_cast<int16_t>(k == 0 ? 4 : 7); x.at = k * kPhrase16 * 4; x.len = kPhrase16 * 4; a.notes.push_back(x); }
    a.length = 8 * kPhrase16;
    Pattern pat;
    phraseToPattern(a, pat);
    pat.authored = pent;
    // the pattern's degrees as the pentatonic voice recorded them: G is its degree 3, the C above its degree 5
    for (std::size_t i = 0; i < pat.pitch.length; ++i)
        for (auto& r : pat.pitch.at(static_cast<int>(i)).notes) { const int m = realizeIn(r, major, 60); r.degree = static_cast<int16_t>(degreeOfPitch(m, pent, 60)); r.octave = 0; }
    Phrase back;
    REQUIRE(phraseFromPattern(pat, 4 * kPhraseTPQ, back));
    REQUIRE(back.notes.size() == 2);
    CHECK(back.notes[0].degree == 4);
    CHECK(back.notes[1].degree == 7);
}
