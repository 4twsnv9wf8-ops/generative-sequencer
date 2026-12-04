// Motif memory and development, and the four Satie modes (Satie addendum, docs/SATIE.md).
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include "genseq/engine.hpp"
#include "genseq/motif.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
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
        e.drainCommands(buf);
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
struct On { MusicalTime t; int p, vel; };
std::vector<On> ons(const std::vector<OutEvent>& all, int channel) {
    std::vector<On> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == channel) out.push_back({x.time, x.d1, x.d2});
    return out;
}
// Groups a line's onsets into phrases (separated by a gap of at least `gap`).
std::vector<std::vector<int>> phrases(const std::vector<On>& o, MusicalTime gap) {
    std::vector<std::vector<int>> out;
    MusicalTime last = -kNever;
    for (const auto& x : o) {
        if (out.empty() || x.t - last >= gap) out.emplace_back();
        if (out.back().empty() || x.t != last) out.back().push_back(x.p);
        last = x.t;
    }
    if (!out.empty()) out.pop_back();                     // the last may be cut off by the end of the render
    return out;
}
MotifSeq seq(std::initializer_list<int> degrees, std::initializer_list<int> durs) {
    MotifSeq m;
    auto d = durs.begin();
    for (int x : degrees) { m.push_back({static_cast<int16_t>(x), static_cast<uint16_t>(*d), false}); if (d + 1 != durs.end()) ++d; }
    return m;
}
std::vector<int> degs(const MotifSeq& m) { std::vector<int> v; for (const auto& x : m) v.push_back(x.rest ? -99 : x.degree); return v; }
std::vector<int> durs(const MotifSeq& m) { std::vector<int> v; for (const auto& x : m) v.push_back(x.dur); return v; }

// A motif voice in C major: one note a quarter, motif C D E C (the third note two steps), 4 steps of silence.
std::string motifScene(const std::string& motifExtra, int seed = 7, const std::string& sceneExtra = "") {
    return R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 120, "tonic": "C", "scale": "major", )" + sceneExtra + R"(
      "voices": [ { "id": "m", "engine": "motif", "channel": 1, "step": "1/4", "register": "C5", "range": ["C4", "C6"], "chordFollow": "key",
                    "motif": { "notes": [0, 1, 2, 0], "durations": [1, 1, 2, 1], "silence": 4 )" + motifExtra + R"( } } ] })";
}
std::vector<On> run(const std::string& text, int bars, Engine* keep = nullptr) {
    Engine local; Engine& e = keep ? *keep : local; std::string err;
    if (!e.prepare(parse(text), &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    return ons(renderTo(e, bars * kQuarter * 4), 0);
}
} // namespace

TEST_CASE("motif: each development, by hand") {
    const MotifSeq m = seq({0, 1, 2, 0}, {1, 1, 2, 2});
    Rng r(1, 2);
    MotifSeq out;
    REQUIRE(developMotif(m, MotifOp::Repeat, r, 3, out)); CHECK(out == m);
    REQUIRE(developMotif(m, MotifOp::Transpose, r, 3, out));
    const int k = out[0].degree;
    CHECK(k != 0); CHECK(std::abs(k) <= 3);
    CHECK((degs(out) == std::vector<int>{k, 1 + k, 2 + k, k})); CHECK(durs(out) == durs(m));
    REQUIRE(developMotif(m, MotifOp::Augment, r, 3, out)); CHECK((durs(out) == std::vector<int>{2, 2, 4, 4})); CHECK(degs(out) == degs(m));
    REQUIRE(developMotif(m, MotifOp::Diminish, r, 3, out)); CHECK((durs(out) == std::vector<int>{1, 1, 1, 1}));
    CHECK(!developMotif(seq({0, 1}, {1, 1}), MotifOp::Diminish, r, 3, out));   // nothing to halve
    // extension: the last two notes again, a step on in the direction the motif travels (here none: down)
    REQUIRE(developMotif(m, MotifOp::Extend, r, 3, out)); CHECK((degs(out) == std::vector<int>{0, 1, 2, 0, 1, -1}));
    REQUIRE(developMotif(seq({0, 2, 4}, {1}), MotifOp::Extend, r, 3, out)); CHECK((degs(out) == std::vector<int>{0, 2, 4, 3, 5}));
    // fragmentation: the head or the tail, half the motif
    REQUIRE(developMotif(m, MotifOp::Fragment, r, 3, out));
    CHECK((degs(out) == std::vector<int>{0, 1} || degs(out) == std::vector<int>{2, 0}));
    CHECK(!developMotif(seq({0, 1}, {1}), MotifOp::Fragment, r, 3, out));
    // ornamentation: a passing note between notes a third apart takes half of the first
    REQUIRE(developMotif(seq({0, 2}, {2, 2}), MotifOp::Ornament, r, 3, out));
    CHECK((degs(out) == std::vector<int>{0, 1, 2})); CHECK((durs(out) == std::vector<int>{1, 1, 2}));
    // else an appoggiatura from above
    REQUIRE(developMotif(seq({0, 0}, {2, 1}), MotifOp::Ornament, r, 3, out));
    CHECK((degs(out) == std::vector<int>{1, 0, 0})); CHECK((durs(out) == std::vector<int>{1, 1, 1}));
    CHECK(!developMotif(seq({0, 4}, {1}), MotifOp::Ornament, r, 3, out));
    REQUIRE(developMotif(m, MotifOp::Invert, r, 3, out)); CHECK((degs(out) == std::vector<int>{0, -1, -2, 0}));
    // a generated motif: n notes, steps and small skips
    MotifSeq g; generateMotif(6, {}, 0, r, g);
    CHECK(g.size() == 6);
    for (std::size_t i = 1; i < g.size(); ++i) CHECK(std::abs(g[i].degree - g[i - 1].degree) <= 3);
}

TEST_CASE("motif: stated as it stands when development is off or locked; the original returns on time") {
    // develop 0: every phrase is the motif
    auto ph = phrases(run(motifScene(R"(, "develop": 0)"), 16), kQuarter * 3);
    REQUIRE(ph.size() >= 6);
    for (const auto& p : ph) CHECK((p == std::vector<int>{72, 74, 76, 72}));
    // locked: the same even when development is certain
    ph = phrases(run(motifScene(R"(, "develop": 1, "locked": true)"), 16), kQuarter * 3);
    for (const auto& p : ph) CHECK((p == std::vector<int>{72, 74, 76, 72}));
    // developing, with the original every third phrase: phrases 0, 3, 6 … are the motif; others vary
    ph = phrases(run(motifScene(R"(, "develop": 1, "returnEvery": 3, "weights": { "transposition": 1 })"), 40), kQuarter * 3);
    REQUIRE(ph.size() >= 9);
    int differ = 0;
    for (std::size_t i = 0; i < ph.size(); ++i) {
        if (i % 3 == 0) CHECK((ph[i] == std::vector<int>{72, 74, 76, 72}));
        else differ += ph[i] != std::vector<int>{72, 74, 76, 72};
    }
    CHECK(differ >= 4);
    // the same seed repeats
    CHECK(phrases(run(motifScene(R"(, "develop": 0.7, "drift": 0.5)"), 32), kQuarter * 3) ==
          phrases(run(motifScene(R"(, "develop": 0.7, "drift": 0.5)"), 32), kQuarter * 3));
}

TEST_CASE("motif: drift carries developments forward; without it every development starts from the motif") {
    // transposition only, without drift: every phrase is the motif moved by at most 2 steps
    auto ph = phrases(run(motifScene(R"(, "develop": 1, "transpose": 2, "weights": { "transposition": 1 })"), 48), kQuarter * 3);
    for (const auto& p : ph) CHECK(std::abs(p[0] - 72) <= 4);
    // with full drift the motif wanders further (transpositions accumulate, folded into the range)
    std::set<int> starts;
    ph = phrases(run(motifScene(R"(, "develop": 1, "drift": 1, "transpose": 2, "weights": { "transposition": 1 })"), 48), kQuarter * 3);
    for (const auto& p : ph) starts.insert(p[0]);
    CHECK(starts.size() >= 4);
}

TEST_CASE("motif: an answering chord under the phrase's last note, held, quieter") {
    const auto o = run(motifScene(R"(, "develop": 0, "response": { "chord": [-7, -3, 0], "length": 3, "velocity": 0.5 })"), 8);
    // phrase: C5 D5 E5 C5 (5 steps), then the answer C4 G4 C5 for 3 steps, then 1 step of silence
    std::vector<int> answer;
    for (const auto& x : o) if (x.t == 5 * kQuarter) answer.push_back(x.p);
    std::sort(answer.begin(), answer.end());
    CHECK((answer == std::vector<int>{60, 67, 72}));
    int vMel = 0, vAns = 0;
    for (const auto& x : o) { if (x.t == 0) vMel = x.vel; if (x.t == 5 * kQuarter) vAns = x.vel; }
    CHECK(vAns < vMel);
    // the next phrase begins after the answer and the remaining silence: 5 + 4 steps
    bool next = false;
    for (const auto& x : o) next |= x.t == 9 * kQuarter && x.p == 72;
    CHECK(next);
}

TEST_CASE("motif: live lock and return, modulation of development and silence, exact resumption") {
    const std::string text = motifScene(R"(, "develop": 1, "drift": 1, "weights": { "transposition": 1 })");
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(text), &err));
    renderTo(e, 32 * kQuarter);
    static OutBuffer out; out.clear();
    e.apply(cmdMotifReturn(0), out);
    e.apply(cmdMotifLock(0, true), out);
    const auto ph = phrases(ons(renderTo(e, 96 * kQuarter), 0), kQuarter * 3);
    REQUIRE(ph.size() >= 4);
    for (std::size_t i = 1; i < ph.size(); ++i) CHECK((ph[i] == std::vector<int>{72, 74, 76, 72}));   // the first may be under way
    // the Space macro lengthens the silence (Silence), Evolution reaches Development
    auto gaps = [&](double space) {
        Engine x; std::string er;
        SceneConfig sc = parse(motifScene(R"(, "develop": 0, "silence": [4, 4])"));
        if (!x.prepare(sc, &er)) return MusicalTime(-1);
        static OutBuffer o; o.clear();
        x.apply(cmdSetMacro(Macro::Space, space), o);
        const auto on = ons(renderTo(x, 64 * kQuarter), 0);
        MusicalTime most = 0;
        for (std::size_t i = 1; i < on.size(); ++i) most = std::max(most, on[i].t - on[i - 1].t);
        return most;
    };
    CHECK(gaps(1.0) > gaps(0.5));
    CHECK(gaps(0.0) < gaps(0.5));
    // resumption: save at three points and continue identically
    for (int cut : {13, 27, 41}) {
        Engine a; REQUIRE(a.prepare(parse(text), &err));
        renderTo(a, cut * kQuarter);
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(parse(text), &err));
        Json j; REQUIRE(Json::parse(st, j, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        const auto ra = ons(renderTo(a, 120 * kQuarter), 0), rb = ons(renderTo(b, 120 * kQuarter), 0);
        REQUIRE(ra.size() == rb.size());
        bool same = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same &= ra[i].t == rb[i].t && ra[i].p == rb[i].p && ra[i].vel == rb[i].vel;
        CHECK(same);
    }
}

TEST_CASE("satie modes: the four presets load, play, stay in range and leave nothing sounding; Gymnopédie keeps its meter") {
    for (const char* name : {"satie_gymnopedie", "satie_gnossienne", "satie_sarabande", "satie_ogive"}) {
        SceneConfig sc; std::string err;
        REQUIRE(loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/" + name + ".json", sc, nullptr, &err));
        Engine e; if (!e.prepare(sc, &err)) return;
        const auto all = renderTo(e, 64 * kQuarter * sc.beatsPerBar);
        std::map<int, int> held;
        long n = 0;
        for (const auto& x : all) {
            const int st = x.status & 0xF0, key = (x.status & 15) * 128 + x.d1;
            if (st == 0x90 && x.d2 > 0) { ++held[key]; ++n; }
            else if (st == 0x80 || (st == 0x90 && x.d2 == 0)) --held[key];
        }
        static OutBuffer out; out.clear();
        e.apply(Command{CommandType::Panic}, out);
        for (const auto& x : out) {
            const int st = x.status & 0xF0;
            if (st == 0x80 || (st == 0x90 && x.d2 == 0)) --held[(x.status & 15) * 128 + x.d1];
        }
        bool clear = true;
        for (const auto& [k, c] : held) clear &= c <= 0;
        CHECK(clear);
        CHECK(n > 100);
        for (const auto& v : sc.voices) if (v.engine == EngineType::Motif) {   // the line and its ornaments stay in range (a texture's chord hangs below it)
            std::map<MusicalTime, int> top;
            for (const auto& x : ons(all, v.channel)) top[x.t] = std::max(top[x.t], x.p);
            bool inRange = true;
            for (const auto& [t, p] : top) inRange &= p >= v.constraints.low && p <= v.constraints.high;
            CHECK(inRange);
        }
        std::printf("  %s: %ld notes\n", name, n);
    }
    // Gymnopédie without humanisation: the bass only on the first beat, the chord only on the second
    SceneConfig sc; std::string err;
    REQUIRE(loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/satie_gymnopedie.json", sc, nullptr, &err));
    for (auto& v : sc.voices) v.human = HumanizeConfig{};
    Engine e; REQUIRE(e.prepare(sc, &err));
    const auto acc = ons(renderTo(e, 32 * 3 * kQuarter), 0);
    bool ok = true; int bass = 0, chord = 0;
    for (const auto& x : acc) {
        const MusicalTime beat = (x.t % (3 * kQuarter)) / kQuarter;
        if (x.p < 48) { ++bass; ok &= beat == 0; } else { ++chord; ok &= beat == 1; }
    }
    CHECK(ok); CHECK(bass == 32); CHECK(chord == 96);
    // and the melody waits four bars
    Engine e2; REQUIRE(e2.prepare(sc, &err));
    const auto mel = ons(renderTo(e2, 16 * 3 * kQuarter), 1);
    REQUIRE(!mel.empty());
    CHECK(mel.front().t >= 4 * 3 * kQuarter - kQuarter / 2);
}

TEST_CASE("motif: several motifs in a form; varied statements share one variant; an intro; a held last note") {
    // A = C D E (each a quarter), B = G F; form A A' A' B A, transposition only, so A' is A moved
    const std::string text = R"({ "seed": 5, "tempo": 120, "tonic": "C", "scale": "major",
      "voices": [ { "id": "m", "engine": "motif", "channel": 1, "step": "1/4", "register": "C5", "range": ["C4", "C6"], "chordFollow": "key",
                    "motif": { "motifs": [ { "notes": [0, 1, 2] }, { "notes": [4, 3], "durations": [1, 2] } ],
                               "form": "A A' A' B A", "intro": 8, "silence": 4, "transpose": 2, "weights": { "transposition": 1 } } } ] })";
    const auto o = run(text, 40);
    REQUIRE(!o.empty());
    CHECK(o.front().t == 8 * kQuarter);                   // the intro: eight steps of silence first
    const auto ph = phrases(o, kQuarter * 3);
    REQUIRE(ph.size() >= 10);
    const std::vector<int> A{72, 74, 76}, B{79, 77};
    for (std::size_t i = 0; i < 10; ++i) {
        switch (i % 5) {
            case 0: case 4: CHECK(ph[i] == A); break;
            case 3: CHECK(ph[i] == B); break;
            case 1: CHECK(ph[i] != A); CHECK(ph[i].size() == 3); CHECK(ph[i][0] < ph[i][1]); CHECK(ph[i][1] < ph[i][2]); break;   // moved, still rising
            case 2: CHECK(ph[i] == ph[i - 1]); break;     // A′ A′: the same variant twice
        }
    }
    CHECK(ph[1] != ph[6]);                                // a fresh variant each time round the form (seed 5)
    // generated motifs: count and a held final note
    MotifSeq g; Rng r(3, 1);
    generateMotif(5, {}, 6, r, g);
    CHECK(g.back().dur >= 6);
    // a bad form is refused
    Json j; SceneConfig sc; std::string err;
    REQUIRE(Json::parse(R"({ "voices": [ { "id": "m", "engine": "motif", "motif": { "notes": [0, 1], "form": "A B" } } ] })", j, &err));
    CHECK(!parseScene(j, sc, &err));
    // state: save during a varied run and continue identically
    for (int cut : {11, 23, 37}) {
        Engine a; REQUIRE(a.prepare(parse(text), &err));
        renderTo(a, cut * kQuarter);
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(parse(text), &err));
        Json js; REQUIRE(Json::parse(st, js, &err));
        REQUIRE(loadRuntimeState(b, js, &err));
        const auto ra = ons(renderTo(a, 120 * kQuarter), 0), rb = ons(renderTo(b, 120 * kQuarter), 0);
        REQUIRE(ra.size() == rb.size());
        bool same = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same &= ra[i].t == rb[i].t && ra[i].p == rb[i].p && ra[i].vel == rb[i].vel;
        CHECK(same);
    }
}

TEST_CASE("motif: textures score each statement in turn, at their own loudness; the chord moves with the line") {
    const std::string text = motifScene(R"(, "develop": 0, "textures": [ { "chord": [0, -7], "velocity": 42 }, { "chord": [0, -2, -4], "velocity": 94 }, { "velocity": 30 } ])");
    const auto o = run(text, 24);
    std::map<MusicalTime, std::vector<On>> at;
    for (const auto& x : o) at[x.t].push_back(x);
    // phrase k starts at 9 quarters × k (5 steps of notes, 4 of silence)
    for (int k = 0; k < 6; ++k) {
        const auto& c = at[k * 9 * kQuarter];
        REQUIRE(!c.empty());
        const int want = k % 3 == 0 ? 2 : k % 3 == 1 ? 3 : 1;
        CHECK(static_cast<int>(c.size()) == want);
        CHECK(c[0].vel == (k % 3 == 0 ? 42 : k % 3 == 1 ? 94 : 30));
        int top = 0; for (const auto& x : c) top = std::max(top, x.p);
        CHECK(top == 72);                                 // the line on top, as written
        if (k % 3 == 0) { std::set<int> ps; for (const auto& x : c) ps.insert(x.p); CHECK((ps == std::set<int>{60, 72})); }
    }
}

TEST_CASE("gravity: stable extensions count as level 2; a bass range under an octave still voices every chord") {
    HarmonicContext h = makeContext(2, "major");          // D major
    MelodicConstraints c; c.gravityPermille = 500;
    CHECK(gravityLevel(1, h, c) == 1);                    // C#, the major seventh: a scale tone
    CHECK(gravityLevel(4, h, c) == 1);                    // E, the ninth
    c.stableMask = static_cast<uint16_t>((1u << 11) | (1u << 2));
    CHECK(gravityLevel(1, h, c) == 2);
    CHECK(gravityLevel(4, h, c) == 2);
    CHECK(gravityLevel(2, h, c) == 4);                    // the anchor and fifth stay above them
    CHECK(gravityLevel(9, h, c) == 3);
    Json j; SceneConfig sc; std::string err;
    REQUIRE(Json::parse(R"({ "gravity": { "amount": 0.4, "stable": ["maj7", "9"] }, "voices": [ { "id": "a", "pitch": [0], "rhythm": ["x"] } ] })", j, &err));
    REQUIRE(parseScene(j, sc, &err));
    CHECK(sc.gravity.stableMask == ((1u << 11) | (1u << 2)));
    REQUIRE(Json::parse(R"({ "gravity": { "stable": ["maj9"] }, "voices": [ { "id": "a", "pitch": [0], "rhythm": ["x"] } ] })", j, &err));
    CHECK(!parseScene(j, sc, &err));
    // bass range D2–A2 holds no B, B♭ or C: the chord still sounds, its bass in the nearest octave
    const std::string text = R"({ "seed": 1, "tempo": 120, "beatsPerBar": 3, "tonic": "D", "scale": "major",
      "harmony": { "progression": ["Imaj7", "vi9", "bVImaj7", "bVII9"], "rhythm": "1 bars" },
      "voices": [ { "id": "c", "engine": "chords", "channel": 1, "step": "1/4", "register": "D4", "range": ["F#3", "A5"], "velocity": [50, 50],
                    "chords": { "voices": 6, "spacing": "open", "bass": "root", "bassRange": ["D2", "A2"] } } ] })";
    Engine e; REQUIRE(e.prepare(parse(text), &err));
    const auto o = ons(renderTo(e, 4 * 3 * kQuarter), 0);
    std::set<MusicalTime> bars;
    for (const auto& x : o) bars.insert(x.t / (3 * kQuarter));
    CHECK(bars.size() == 4);
}

TEST_CASE("gravity sweep: more Gravity, more time on the tonic and less instability") {
    // the reference pack's check: the same seeds at five amounts (tools/satie/gravity_sweep.py does 40)
    auto measure = [](double g) {
        long tonic = 0, n = 0; long inst = 0;
        for (int seed = 1; seed <= 8; ++seed) {
            const std::string text = R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 72, "tonic": "C", "scale": "major", "gravity": { "amount": )" + std::to_string(g) + R"( },
              "voices": [ { "id": "mel", "engine": "steps", "channel": 1, "step": "1/8", "register": "C5", "range": ["G4", "C6"], "weights": "equal",
                            "steps": { "pitchLength": 7, "rhythmLength": 12, "density": 0.6 },
                            "mutation": { "every": "cycle", "probability": 1.0, "count": 2 } } ] })";
            Engine e; std::string err;
            if (!e.prepare(parse(text), &err)) return std::pair<double, double>{-1, -1};
            static constexpr int kLevel[12] = {4, 0, 1, 0, 2, 1, 0, 3, 0, 1, 0, 1};
            for (const auto& x : ons(renderTo(e, 32 * 4 * kQuarter), 0)) { tonic += x.p % 12 == 0; inst += 4 - kLevel[x.p % 12]; ++n; }
        }
        return std::pair<double, double>{static_cast<double>(tonic) / static_cast<double>(n), static_cast<double>(inst) / (4.0 * static_cast<double>(n))};
    };
    std::vector<std::pair<double, double>> r;
    for (double g : {0.0, 0.25, 0.5, 0.75, 1.0}) r.push_back(measure(g));
    for (std::size_t i = 0; i < r.size(); ++i) std::printf("  G %.2f: tonic %.3f, instability %.3f\n", 0.25 * static_cast<double>(i), r[i].first, r[i].second);
    CHECK(r[4].first > r[2].first); CHECK(r[2].first > r[0].first);
    CHECK(r[4].second < r[2].second); CHECK(r[2].second < r[0].second);
}

TEST_CASE("motif: Gravity draws transposed phrases to end on the anchor; off leaves them as they were") {
    // a motif ending on E (degree 2): transpositions only, with drift so they accumulate
    auto endings = [&](const std::string& gravity) {
        long home = 0, n = 0;
        for (int seed = 1; seed <= 6; ++seed) {
            const std::string text = R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 120, "tonic": "C", "scale": "major", )" + gravity + R"(
              "voices": [ { "id": "m", "engine": "motif", "channel": 1, "step": "1/4", "register": "C5", "range": ["C4", "C6"], "chordFollow": "key",
                            "motif": { "notes": [0, 1, 2], "silence": 3, "develop": 1, "drift": 1, "transpose": 3, "weights": { "transposition": 1 } } } ] })";
            for (const auto& p : phrases(run(text, 64), kQuarter * 2)) { home += p.back() % 12 == 0; ++n; }
        }
        return static_cast<double>(home) / static_cast<double>(std::max(1L, n));
    };
    const double strong = endings(R"("gravity": 1.0,)"), weak = endings(R"("gravity": 0.1,)"), off = endings("");
    std::printf("  phrases ending on the tonic: strong %.2f, weak %.2f, off %.2f\n", strong, weak, off);
    CHECK(strong > weak + 0.15);
    CHECK(strong > off + 0.15);
    // off is the engine as it was: identical to gravity none
    CHECK(phrases(run(motifScene(R"(, "develop": 1, "drift": 1)"), 32), kQuarter * 3) ==
          phrases(run(motifScene(R"(, "develop": 1, "drift": 1)", 7, R"("gravity": "none",)"), 32), kQuarter * 3));
}

namespace {
// A written line of eight notes, one cycle a bar, ornamented live half the time.
std::string ornScene() {
    return R"({ "seed": 11, "tempo": 120, "tonic": "C", "scale": "major", "chromaticism": 0.5,
      "voices": [ { "id": "m", "channel": 1, "step": "1/8", "register": "C5", "range": ["C4", "C6"], "chordFollow": "key",
                    "pattern": { "pitch": [0, 2, 4, 2, 5, 4, 2, 0], "rhythm": "xxxxxxxx" }, "velocity": [80, 80],
                    "ornament": { "mode": "expressive", "rate": 0.5, "length": "1/32" } } ] })";
}
// Onsets of one bar (8 eighths at 120 BPM), as offsets from the bar's start.
std::vector<std::pair<MusicalTime, int>> bar(const std::vector<On>& o, int b) {
    std::vector<std::pair<MusicalTime, int>> out;
    for (const auto& x : o) if (x.t >= b * 4 * kQuarter && x.t < (b + 1) * 4 * kQuarter) out.push_back({x.t - b * 4 * kQuarter, x.p});
    return out;
}
} // namespace

TEST_CASE("ornaments: committed into the pattern they repeat exactly; freed they are chosen again; recall undoes") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(ornScene()), &err));
    const auto live = ons(renderTo(e, 4 * 4 * kQuarter), 0);
    CHECK(bar(live, 2) != bar(live, 3));                  // live: each bar ornamented afresh
    static OutBuffer out; out.clear();
    e.apply(cmdOrnamentCommit(0, true), out);
    const auto fixed = ons(renderTo(e, 10 * 4 * kQuarter), 0);
    CHECK(bar(fixed, 4) == bar(live, 3));                 // the bar last heard, now written
    for (int b = 5; b < 10; ++b) CHECK(bar(fixed, b) == bar(fixed, 4));
    int written = 0;
    for (int i = 0; i < 8; ++i) written += e.voice(0).mem.current().pitch.at(i).orn.state == 2;
    CHECK(written > 0);
    // saved and resumed: the written ornaments and the heard ones come back exactly
    const std::string st = saveRuntimeState(e).dump();
    Engine b2; REQUIRE(b2.prepare(parse(ornScene()), &err));
    Json js; REQUIRE(Json::parse(st, js, &err));
    REQUIRE(loadRuntimeState(b2, js, &err));
    {
        Engine a2; REQUIRE(a2.prepare(parse(ornScene()), &err));
        REQUIRE(loadRuntimeState(a2, js, &err));
        const auto ra = ons(renderTo(a2, 14 * 4 * kQuarter), 0), rb = ons(renderTo(e, 14 * 4 * kQuarter), 0);
        REQUIRE(ra.size() == rb.size());
        bool same = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same &= ra[i].t == rb[i].t && ra[i].p == rb[i].p;
        CHECK(same);
    }
    // free: chosen live again
    e.apply(cmdOrnamentCommit(0, false), out);
    const auto again = ons(renderTo(e, 20 * 4 * kQuarter), 0);
    bool differs = false;
    for (int b = 15; b < 19; ++b) differs |= bar(again, b) != bar(again, b + 1);
    CHECK(differs);
    for (int i = 0; i < 8; ++i) CHECK(e.voice(0).mem.current().pitch.at(i).orn.state == 0);
    // recall the snapshot taken at the free: the written pattern returns
    e.apply(Command{CommandType::Recall, 0, 0, 0, 0}, out);
    int back = 0;
    for (int i = 0; i < 8; ++i) back += e.voice(0).mem.current().pitch.at(i).orn.state == 2;
    CHECK(back == written);
}

TEST_CASE("satie controls: two new macros, the rest reused; Resolution in three parts, each on its own and all together") {
    CHECK(macroIndex("phraseLength") >= 0); CHECK(macroIndex("resolution") >= 0);
    for (const char* n : {"activity", "movement", "ambiguity", "silence", "richness", "expression"}) CHECK(macroIndex(n) < 0);   // names for existing controls
    // at the middle the Resolution macro leaves the music as written
    const std::string g = std::string(GENSEQ_SOURCE_DIR) + "/presets/satie_gnossienne.json";
    auto render = [&](const char* macro, double value, int bars) {
        SceneConfig sc; std::string err;
        loadSceneFile(g, sc, nullptr, &err);
        Engine e; e.prepare(sc, &err);
        static OutBuffer o; o.clear();
        if (macro) e.apply(cmdSetMacro(static_cast<Macro>(macroIndex(macro)), value), o);
        return renderTo(e, bars * 4 * kQuarter);
    };
    const auto plain = render(nullptr, 0, 16), mid = render("resolution", 0.5, 16);
    REQUIRE(plain.size() == mid.size());
    bool same = true;
    for (std::size_t i = 0; i < plain.size(); ++i) same &= plain[i].time == mid[i].time && plain[i].d1 == mid[i].d1;
    CHECK(same);
    // a generated line over weighted harmony: melodic, harmonic and ornamental resolution, set apart or by the macro
    struct Out { double tonic; double resolving; long unresolved; };
    auto measure = [&](const std::function<void(Engine&)>& set) {
        long f = 0, n = 0, res = 0, moves = 0, unres = 0;
        for (int seed = 1; seed <= 6; ++seed) {
            const std::string text = R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 72, "tonic": "C", "scale": "major", "chromaticism": 0.6,
              "harmony": { "mode": "weighted", "rhythm": "1 bars", "tension": 0.5 },
              "voices": [ { "id": "mel", "engine": "steps", "channel": 1, "step": "1/8", "register": "C5", "range": ["G4", "C6"], "weights": "equal",
                            "chordFollow": "key", "steps": { "pitchLength": 7, "rhythmLength": 12, "density": 0.6 }, "mutation": { "every": "cycle", "probability": 1.0, "count": 2 },
                            "ornament": { "mode": "ambiguous", "rate": 0.5, "length": "1/32", "resolution": "delayed" } },
                          { "id": "ch", "engine": "chords", "channel": 2, "step": "1/1", "register": "C4", "range": ["E3", "E4"], "velocity": [50, 50],
                            "chords": { "voices": 3, "bass": "root", "bassRange": ["C2", "B2"] } } ] })";
            Engine e; std::string err;
            if (!e.prepare(parse(text), &err)) { std::printf("  %s\n", err.c_str()); return Out{}; }
            set(e);
            const auto all = renderTo(e, 32 * 4 * kQuarter);
            for (const auto& x : ons(all, 0)) { f += x.p % 12 == 0; ++n; }
            std::vector<int> roots;                           // the bass of each chord, as a degree of C major
            for (const auto& x : ons(all, 1)) if (x.p < 48) roots.push_back(x.p % 12);
            static constexpr int kDeg[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
            static constexpr int kStable[7] = {4, 1, 1, 2, 3, 2, 0};
            for (std::size_t i = 1; i < roots.size(); ++i) {
                const int a = kDeg[roots[i - 1]], b = kDeg[roots[i]];
                if (a < 0 || b < 0 || a == b) continue;
                ++moves; res += b == (a + 3) % 7 || kStable[b] > kStable[a];
            }
            unres += static_cast<long>(e.voice(0).ornUnresolved);
        }
        return Out{static_cast<double>(f) / static_cast<double>(std::max(1L, n)), static_cast<double>(res) / static_cast<double>(std::max(1L, moves)), unres};
    };
    static OutBuffer o;
    const Out base = measure([](Engine&) {});
    const Out mel = measure([](Engine& e) { e.apply(cmdResolution(ResolutionPart::Melodic, 1.0), o); });
    const Out har = measure([](Engine& e) { e.apply(cmdResolution(ResolutionPart::Harmonic, 1.0), o); });
    const Out orn0 = measure([](Engine& e) { e.apply(cmdResolution(ResolutionPart::Ornamental, 0.0), o); });
    const Out orn1 = measure([](Engine& e) { e.apply(cmdResolution(ResolutionPart::Ornamental, 1.0), o); });
    const Out hi = measure([](Engine& e) { e.apply(cmdSetMacro(Macro::Resolution, 1.0), o); });
    const Out lo = measure([](Engine& e) { e.apply(cmdSetMacro(Macro::Resolution, 0.0), o); });
    std::printf("  tonic share: base %.3f, melodic 1 %.3f, macro 1 %.3f, macro 0 %.3f\n", base.tonic, mel.tonic, hi.tonic, lo.tonic);
    std::printf("  resolving chord moves: base %.3f, harmonic 1 %.3f, macro 1 %.3f\n", base.resolving, har.resolving, hi.resolving);
    std::printf("  unresolved-capable ornaments: ornamental 0 %ld, 1 %ld\n", orn0.unresolved, orn1.unresolved);
    CHECK(mel.tonic > base.tonic + 0.03);                 // each part moves its own thing …
    CHECK(std::abs(mel.resolving - base.resolving) < 1e-9);   // … and not the others
    CHECK(har.resolving > base.resolving + 0.08);
    CHECK(std::abs(har.tonic - base.tonic) < 0.03);
    CHECK(hi.tonic > lo.tonic + 0.03);                    // the macro moves all three
    CHECK(hi.resolving > lo.resolving);
    CHECK(orn0.unresolved > 0);                           // unresolved dissonance stays possible …
    CHECK(orn1.unresolved == 0);                          // … and at full ornamental resolution everything resolves
    // Phrase length: a motif's phrases longer at 1 than at 0
    const std::string text = motifScene(R"(, "develop": 1, "weights": { "extension": 1, "fragmentation": 1 })");
    auto mean = [&](double v) {
        Engine e; std::string err; e.prepare(parse(text), &err);
        static OutBuffer o; o.clear();
        e.apply(cmdSetMacro(Macro::PhraseLength, v), o);
        const auto ph = phrases(ons(renderTo(e, 160 * kQuarter), 0), kQuarter * 3);
        long s = 0; for (const auto& p : ph) s += static_cast<long>(p.size());
        return static_cast<double>(s) / static_cast<double>(std::max<std::size_t>(1, ph.size()));
    };
    const double longer = mean(1.0), shorter = mean(0.0);
    std::printf("  notes per phrase: Phrase length 1 %.2f, 0 %.2f\n", longer, shorter);
    CHECK(longer > shorter);
}

TEST_CASE("gnossienne: the harmony may go beyond the melody's collection; fitting to it is an option") {
    const std::string g = std::string(GENSEQ_SOURCE_DIR) + "/presets/satie_gnossienne.json";
    auto chordPcs = [&](const char* fit, uint16_t& outside, int& fitted, int& chords) {
        SceneConfig sc; std::string err;
        if (!loadSceneFile(g, sc, nullptr, &err)) return;
        if (std::string(fit) == "strict") sc.voices[0].chords.fitPermille = 1000;
        else if (std::string(fit) == "half") sc.voices[0].chords.fitPermille = 500;
        Engine e; if (!e.prepare(sc, &err)) return;
        const auto all = renderTo(e, 64 * 4 * kQuarter);
        // the F collection: F G A♭ B C D♭ E♭
        const uint16_t col = (1u << 5) | (1u << 7) | (1u << 8) | (1u << 11) | (1u << 0) | (1u << 1) | (1u << 3);
        outside = 0; fitted = 0; chords = 0;
        std::vector<int> bass;
        for (const auto& x : ons(all, 0)) { if (!(col >> (x.p % 12) & 1u)) outside |= static_cast<uint16_t>(1u << (x.p % 12)); if (x.p < 53) bass.push_back(x.p % 12); }
        for (int b : bass) { ++chords; fitted += b == 11; }   // iv's root fitted: B♭ → B
    };
    uint16_t freeOut = 0, strictOut = 0, halfOut = 0; int f0 = 0, f1 = 0, fh = 0, n0 = 0, n1 = 0, nh = 0;
    chordPcs("free", freeOut, f0, n0); chordPcs("strict", strictOut, f1, n1); chordPcs("half", halfOut, fh, nh);
    CHECK((freeOut >> 10 & 1u));      // free (default): B♭ minor under the F collection
    CHECK(f0 == 0);
    CHECK(strictOut == 0);            // strict: every chord tone in the collection
    CHECK(f1 > 0);
    CHECK((halfOut >> 10 & 1u));      // between: some chords fitted, some not
    CHECK(fh > 0);
    CHECK(fh < f1);
    // fit is a choice of the scene: the preset as written is unchanged by naming it
    SceneConfig a; std::string err; REQUIRE(loadSceneFile(g, a, nullptr, &err));
    CHECK(a.voices[0].chords.fitPermille == 0);
    CHECK(a.voices[0].chords.fitVoiceId == "mel");
}

TEST_CASE("ogive: exact by default; transposition, modal reinterpretation, augmentation and reharmonization on request") {
    const std::string g = std::string(GENSEQ_SOURCE_DIR) + "/presets/satie_ogive.json";
    const MusicalTime bar = 4 * kQuarter;
    struct Take { std::vector<std::vector<int>> chant, chords; std::set<int> pcs; };
    auto take = [&](const std::function<void(SceneConfig&)>& set) {
        SceneConfig sc; std::string err; Take t;
        if (!loadSceneFile(g, sc, nullptr, &err)) return t;
        set(sc);
        Engine e; if (!e.prepare(sc, &err)) return t;
        const auto o = ons(renderTo(e, 64 * bar), 0);
        // each attack: the chant on top, the chord below it; statements cut every 19 notes (the chant's length)
        std::map<MusicalTime, std::vector<int>> at;
        for (const auto& x : o) { at[x.t].push_back(x.p); t.pcs.insert(x.p % 12); }
        std::vector<int> line, below;
        for (auto& [time, ps] : at) {
            std::sort(ps.begin(), ps.end());
            line.push_back(ps.back());
            for (std::size_t i = 0; i + 1 < ps.size(); ++i) below.push_back(ps[i] - ps.back());
            below.push_back(99);
            if (line.size() == 19) { t.chant.push_back(line); t.chords.push_back(below); line.clear(); below.clear(); }
        }
        return t;
    };
    auto only = [](MotifOp op, int gravity = -1) {
        return [op, gravity](SceneConfig& sc) {
            auto& mc = sc.voices[0].motif; mc.developPermille = 1000; mc.weights.fill(0); mc.weights[static_cast<std::size_t>(op)] = 1;
            if (gravity >= 0) sc.gravity.amountPermille = gravity;
        };
    };
    const Take exact = take([](SceneConfig&) {});
    REQUIRE(exact.chant.size() >= 4);
    // consonant scoring: no tritone in any chord under the chant; without it, the thin texture puts B under F
    auto tritones = [&](bool consonant) {
        SceneConfig sc; std::string err; loadSceneFile(g, sc, nullptr, &err);
        sc.voices[0].motif.consonant = consonant;
        Engine e; e.prepare(sc, &err);
        std::map<MusicalTime, std::set<int>> at;
        for (const auto& x : ons(renderTo(e, 32 * bar), 0)) at[x.t].insert(x.p % 12);
        int n = 0;
        for (const auto& [time, pcs] : at) { bool tt = false; for (int a : pcs) tt |= pcs.count((a + 6) % 12) > 0; n += tt; }
        return n;
    };
    CHECK(tritones(true) == 0);
    CHECK(tritones(false) > 0);
    bool same = true;
    for (const auto& c : exact.chant) same &= c == exact.chant[0];
    CHECK(same);                                              // exact repetition, the default
    CHECK(exact.pcs.count(10) == 0);                         // D dorian: no B♭, no F♯
    CHECK(exact.pcs.count(6) == 0);
    // modal: the same line in Aeolian or Mixolydian on D (B♭ or F♯ appear), its contour unchanged
    const Take modal = take(only(MotifOp::Modal));
    CHECK((modal.pcs.count(10) + modal.pcs.count(6)) > 0);
    bool contour = true;
    for (const auto& c : modal.chant) {
        if (c.size() != exact.chant[0].size()) { contour = false; break; }
        for (std::size_t i = 1; i < c.size(); ++i) contour &= (c[i] > c[i - 1]) == (exact.chant[0][i] > exact.chant[0][i - 1]) && (c[i] == c[i - 1]) == (exact.chant[0][i] == exact.chant[0][i - 1]);
    }
    CHECK(contour);
    // reharmonization: the chant itself untouched, the chords below it changed
    const Take re = take(only(MotifOp::Reharmonize));
    bool chant = true, changed = false;
    for (std::size_t i = 0; i < re.chant.size(); ++i) chant &= re.chant[i] == exact.chant[0];
    for (std::size_t i = 0; i < re.chords.size() && i < exact.chords.size(); ++i) changed |= re.chords[i] != exact.chords[i];
    CHECK(chant);
    CHECK(changed);
    // Gravity draws the readings toward stable roots: more chords rooted on D with Gravity high than at 0
    auto rootsOnD = [&](int gravity) {
        SceneConfig sc; std::string err; loadSceneFile(g, sc, nullptr, &err);
        only(MotifOp::Reharmonize, gravity)(sc);
        Engine e; e.prepare(sc, &err);
        long d = 0, n = 0;
        std::map<MusicalTime, std::vector<int>> at;
        for (const auto& x : ons(renderTo(e, 128 * bar), 0)) at[x.t].push_back(x.p);
        for (auto& [time, ps] : at) {
            std::set<int> pc; for (int p2 : ps) pc.insert(p2 % 12);
            for (int r : pc) if (pc.count((r + 7) % 12) && (pc.count((r + 3) % 12) || pc.count((r + 4) % 12))) { ++n; d += r == 2; break; }
        }
        return static_cast<double>(d) / static_cast<double>(std::max(1L, n));
    };
    const double d0 = rootsOnD(0), d1 = rootsOnD(1000);
    std::printf("  reharmonization: chords on D, Gravity 0 %.3f, Gravity 1 %.3f\n", d0, d1);
    CHECK(d1 > d0 + 0.05);
    // transposition and augmentation as before
    const Take tr = take(only(MotifOp::Transpose)), au = take(only(MotifOp::Augment));
    bool moved = false; for (const auto& c : tr.chant) moved |= c != exact.chant[0];
    CHECK(moved);
    CHECK(au.chant.size() < exact.chant.size());              // twice as long: fewer statements in the same time
    std::printf("  statements in 64 bars: exact %zu, augmented %zu\n", exact.chant.size(), au.chant.size());
    // saved state resumes exactly in the middle of varied statements
    SceneConfig sc; std::string err; REQUIRE(loadSceneFile(g, sc, nullptr, &err));
    sc.voices[0].motif.developPermille = 1000;
    sc.voices[0].motif.form.push_back({0, true}); sc.voices[0].motif.form.push_back({0, true}); sc.voices[0].motif.form.push_back({0, false});   // A′ A′ A: a shared variant
    for (MusicalTime cut : {9 * bar + kQuarter + 5 * kTick, 23 * bar, 31 * bar + 3 * kQuarter}) {
        Engine a; REQUIRE(a.prepare(sc, &err));
        renderTo(a, cut);
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(sc, &err));
        Json j; REQUIRE(Json::parse(st, j, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        const auto ra = ons(renderTo(a, 64 * bar), 0), rb = ons(renderTo(b, 64 * bar), 0);
        REQUIRE(ra.size() == rb.size());
        bool same2 = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same2 &= ra[i].t == rb[i].t && ra[i].p == rb[i].p && ra[i].vel == rb[i].vel;
        CHECK(same2);
    }
}

namespace {
struct Nt { MusicalTime on, off; int p, vel; bool operator==(const Nt&) const = default; };
std::vector<Nt> notesOn(const std::vector<OutEvent>& all, int channel) {
    std::vector<Nt> out; std::map<int, std::vector<std::size_t>> open;
    for (const auto& x : all) {
        if ((x.status & 15) != channel) continue;
        const bool on = (x.status & 0xF0) == 0x90 && x.d2 > 0, off = (x.status & 0xF0) == 0x80 || ((x.status & 0xF0) == 0x90 && x.d2 == 0);
        if (on) { open[x.d1].push_back(out.size()); out.push_back({x.time, kNever, x.d1, x.d2}); }
        else if (off && !open[x.d1].empty()) { out[open[x.d1].front()].off = x.time; open[x.d1].erase(open[x.d1].begin()); }
    }
    return out;
}
std::vector<Nt> within(const std::vector<Nt>& n, MusicalTime a, MusicalTime b, MusicalTime shift = 0) {
    std::vector<Nt> out;
    for (auto x : n) if (x.on >= a && x.on < b) { x.on += shift; if (x.off != kNever) x.off += shift; out.push_back(x); }
    return out;
}
} // namespace

TEST_CASE("take: a phrase as it sounded, captured exactly, looped in the voice's place; release returns to the live voice") {
    const std::string g = std::string(GENSEQ_SOURCE_DIR) + "/presets/satie_gnossienne.json";
    SceneConfig sc; std::string err; REQUIRE(loadSceneFile(g, sc, nullptr, &err));
    const MusicalTime bar = 4 * kQuarter;
    Engine ref; REQUIRE(ref.prepare(sc, &err));
    const auto rall = renderTo(ref, 40 * bar);
    Engine e; REQUIRE(e.prepare(sc, &err));
    auto all = renderTo(e, 8 * bar + kQuarter + 37 * kTick);   // mid-bar: the take is bars 7–8, played from bar 10
    static OutBuffer o; o.clear();
    e.apply(cmdTake(1, 2), o);
    auto more = renderTo(e, 22 * bar + 2 * kQuarter);
    all.insert(all.end(), more.begin(), more.end());
    e.apply(cmdTake(1, 0), o);                                  // release mid-bar
    more = renderTo(e, 40 * bar);
    all.insert(all.end(), more.begin(), more.end());
    const MusicalTime L = e.outputLatency(), tol = kQuarter / 8;
    const auto mel = notesOn(all, 1), rmel = notesOn(rall, 1);
    const auto src = within(rmel, 6 * bar + L - tol, 8 * bar + L - tol);
    REQUIRE(src.size() >= 4);
    // the take, cycle by cycle: every onset, length, pitch and velocity as heard, nothing else
    bool exact = true; int cycles = 0;
    for (MusicalTime s = 9 * bar; s + 2 * bar <= 22 * bar; s += 2 * bar, ++cycles) {
        auto got = within(mel, s + L - tol, s + 2 * bar + L - tol);
        auto want = within(src, 0, kNever, s - 6 * bar);
        exact &= got == want;
    }
    std::printf("  take: %zu notes, %d cycles exact\n", src.size(), cycles);
    CHECK(cycles == 6);
    CHECK(exact);
    CHECK(within(mel, 0, 6 * bar + L - tol) == within(rmel, 0, 6 * bar + L - tol));   // before: unchanged
    // the generation ran on silently: after release the voice is where it would have been
    CHECK(within(mel, 23 * bar, 40 * bar) == within(rmel, 23 * bar, 40 * bar));
    CHECK(notesOn(all, 0) == notesOn(rall, 0));                 // other voices untouched
    // saved state: resumed mid-take, the take continues exactly
    {
        Engine a; REQUIRE(a.prepare(sc, &err)); renderTo(a, 8 * bar + kQuarter); a.apply(cmdTake(1, 2), o); renderTo(a, 13 * bar + 3 * kQuarter + 11 * kTick);
        Engine b; REQUIRE(b.prepare(sc, &err));
        Json j; REQUIRE(Json::parse(saveRuntimeState(a).dump(), j, &err)); REQUIRE(loadRuntimeState(b, j, &err));
        CHECK(notesOn(renderTo(a, 30 * bar), 1) == notesOn(renderTo(b, 30 * bar), 1));
    }
    // written into the scene: the same take plays from the start; takeAgain after release
    {
        std::string notes;
        for (const auto& n : src) {
            if (!notes.empty()) notes += ", ";
            char b[160];
            std::snprintf(b, sizeof b, "[%.17g, %.17g, %d, %d]", static_cast<double>(n.on - L - 6 * bar) / static_cast<double>(kTick),
                          static_cast<double>(n.off - n.on) / static_cast<double>(kTick), n.p, n.vel);
            notes += b;
        }
        bool aligned = true; for (const auto& n : src) aligned &= (n.on - L - 6 * bar) >= 0;
        if (aligned) {
            const std::string text = R"({ "tempo": 64, "voices": [ { "id": "m", "engine": "steps", "channel": 2, "take": { "bars": 2, "notes": [ )" + notes + R"( ] } } ] })";
            Engine t; REQUIRE(t.prepare(parse(text), &err));
            const auto tn = notesOn(renderTo(t, 4 * bar), 1);
            const MusicalTime L2 = t.outputLatency();
            CHECK(within(tn, 0, 2 * bar + L2) == within(src, 0, kNever, -6 * bar - L + L2));
        }
        CHECK(aligned);
        // takeJson writes the captured take as the same block
        Engine c; REQUIRE(c.prepare(sc, &err)); renderTo(c, 8 * bar + kQuarter); c.apply(cmdTake(1, 2), o);
        const Json tj = takeJson(c, 1);
        REQUIRE(tj.isObject());
        CHECK(tj.get("bars")->asInt() == 2);
        CHECK(tj.get("notes")->size() == src.size());
        CHECK(takeJson(c, 0).isNull());
    }
}
