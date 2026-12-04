// Markov chains, cellular automata and recording into pattern memory.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include "genseq/engine.hpp"
#include "genseq/midi.hpp"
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
const MusicalTime bar = 4 * kQuarter, s16 = kQuarter / 4;
bool sameRun(const std::vector<On>& a, const std::vector<On>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) if (a[i].t != b[i].t || a[i].p != b[i].p || a[i].vel != b[i].vel) return false;
    return true;
}
void resumes(const std::string& text, std::initializer_list<int> cuts, MusicalTime end, int channel) {
    std::string err;
    for (int cut : cuts) {
        Engine a; REQUIRE(a.prepare(parse(text), &err));
        renderTo(a, cut * kQuarter + 7 * kTick);
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(parse(text), &err));
        Json j; REQUIRE(Json::parse(st, j, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        CHECK(sameRun(ons(renderTo(a, end), channel), ons(renderTo(b, end), channel)));
    }
}
} // namespace

TEST_CASE("markov: tables count transitions, back off to shorter contexts, and halve when full") {
    MarkovModel m;
    MarkovHist h;
    for (int k = 0; k < 40; ++k) for (int d : {0, 1, 2, 1}) m.learn(h, false, d, 1);
    Rng r(1, 2);
    // order 1: after 0 always 1; after 1, 0 or 2
    std::set<int> after0, after1;
    for (int k = 0; k < 200; ++k) {
        after0.insert(markovDegree(markovDraw(m.pitch, 1, -1, markovPitchState(0), r)));
        after1.insert(markovDegree(markovDraw(m.pitch, 1, -1, markovPitchState(1), r)));
    }
    CHECK(after0 == std::set<int>{1});
    CHECK((after1 == std::set<int>{0, 2}));
    // order 2: after (0, 1) always 2, after (2, 1) always 0
    std::set<int> a01, a21;
    for (int k = 0; k < 200; ++k) {
        a01.insert(markovDegree(markovDraw(m.pitch, 2, markovPitchState(0), markovPitchState(1), r)));
        a21.insert(markovDegree(markovDraw(m.pitch, 2, markovPitchState(2), markovPitchState(1), r)));
    }
    CHECK(a01 == std::set<int>{2});
    CHECK(a21 == std::set<int>{0});
    // an unseen context falls back: order 2 unknown → order 1 → order 0
    int used = -2;
    const int k1 = markovDraw(m.pitch, 2, markovPitchState(5), markovPitchState(0), r, &used);
    CHECK_EQ(used, 1); CHECK_EQ(markovDegree(k1), 1);
    markovDraw(m.pitch, 2, -1, markovPitchState(9), r, &used);
    CHECK_EQ(used, 0);
    MarkovTable empty;
    CHECK_EQ(markovDraw(empty, 2, 1, 2, r, &used), -1);
    // halving: counts stay proportional and below the limit
    MarkovTable t;
    for (int k = 0; k < 70000; ++k) t.add(0, k % 3 == 0 ? 1 : 2);
    const MarkovRow* row = t.find(0);
    REQUIRE(row);
    CHECK(row->n[2] > row->n[1]);
    CHECK(row->n[2] < 65535);
    const int ratio = static_cast<int>(row->n[2] * 100 / std::max<int>(1, row->n[1]));
    CHECK(ratio >= 190 && ratio <= 210);
}

TEST_CASE("markov: a voice plays the tendencies of its written phrases, in pitch and rhythm") {
    const std::string text = R"({ "seed": 5, "tempo": 120, "voices": [ { "id": "mk", "engine": "markov", "step": "1/16", "gate": 0.9,
        "markov": { "order": 1, "learn": [ { "notes": [0, 2, 4, 2, 0, 2, 4, 2, 0, 2, 4, 2], "durations": [2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2] } ] } } ] })";
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(text), &err));
    const auto on = ons(renderTo(e, 16 * bar), 0);
    REQUIRE(on.size() > 40);
    std::set<int> pcs;
    std::map<int, std::set<int>> next;
    bool evenGaps = true;
    for (std::size_t i = 0; i < on.size(); ++i) {
        pcs.insert(on[i].p % 12);
        if (i + 1 < on.size()) { next[on[i].p % 12].insert(on[i + 1].p % 12); evenGaps &= on[i + 1].t - on[i].t == 2 * s16; }
    }
    CHECK((pcs == std::set<int>{0, 4, 7}));
    CHECK((next[0] == std::set<int>{4}));            // C only ever goes to E
    CHECK((next[7] == std::set<int>{4}));            // G only ever goes to E
    CHECK((next[4] == std::set<int>{0, 7}));
    CHECK(evenGaps);                                 // every length learned was an eighth
}

TEST_CASE("markov: order 2 keeps a longer shape; change 0 loops the pattern; novelty strays") {
    auto line = [](int order, double change, double novelty) {
        char buf[600];
        std::snprintf(buf, sizeof buf, R"({ "seed": 9, "tempo": 120, "voices": [ { "id": "mk", "engine": "markov", "step": "1/16",
            "markov": { "order": %d, "change": %g, "novelty": %g, "length": 8, "learn": [ { "notes": [0, 1, 2, 1, 0, 1, 2, 1, 0, 1, 2, 1, 0], "durations": [1,1,1,1,1,1,1,1,1,1,1,1,1] } ] } } ] })",
                      order, change, novelty);
        std::string err; Engine e;
        if (!e.prepare(parse(buf), &err)) std::printf("  %s\n", err.c_str());
        return ons(renderTo(e, 8 * bar), 0);
    };
    // order 2: up and down strictly, C D E D C D E D …
    const auto o2 = line(2, 1.0, 0.0);
    REQUIRE(o2.size() > 64);
    bool strict = true;
    for (std::size_t i = 2; i < o2.size(); ++i) {
        const int a = o2[i - 2].p, b = o2[i - 1].p, c = o2[i].p;
        if (b > a) strict &= c > b || (c < b && b % 12 == 4);   // rising: on to E, then turn
        if (b < a) strict &= c < b || (c > b && b % 12 == 0);
    }
    CHECK(strict);
    const auto o1 = line(1, 1.0, 0.0);              // order 1 forgets the direction: D may turn back
    bool turned = false;
    for (std::size_t i = 2; i < o1.size(); ++i) if (o1[i - 1].p % 12 == 2 && o1[i].p == o1[i - 2].p) turned = true;
    CHECK(turned);
    // change 0: the first eight events loop exactly
    const auto lp = line(1, 0.0, 0.0);
    REQUIRE(lp.size() >= 24);
    bool loops = true;
    for (std::size_t i = 8; i < lp.size(); ++i) loops &= lp[i].p == lp[i - 8].p && lp[i].t - lp[i - 8].t == 8 * s16;
    CHECK(loops);
    // novelty: some notes outside what was taught
    const auto nv = line(1, 1.0, 0.6);
    int outside = 0;
    for (const auto& n : nv) outside += (n.p % 12 != 0 && n.p % 12 != 2 && n.p % 12 != 4);
    CHECK(outside > 0);
}

TEST_CASE("markov: learns from another voice as it plays, and on command") {
    const std::string text = R"({ "seed": 3, "tempo": 120, "voices": [
        { "id": "src", "engine": "steps", "channel": 1, "step": "1/8", "gate": 0.5, "pattern": { "pitch": [0, 4, 2, 4], "rhythm": "x" } },
        { "id": "mk", "engine": "markov", "channel": 2, "step": "1/16", "markov": { "order": 1, "from": "src" } } ] })";
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(text), &err));
    const auto all = renderTo(e, 24 * bar);
    std::set<int> late, early;
    for (const auto& n : ons(all, 1)) (n.t >= 12 * bar ? late : early).insert(n.p % 12);
    CHECK(e.voice(1).mk.learned > 100);
    CHECK((late == std::set<int>{0, 4, 7}));         // later: only what the source plays
    // The source's rhythm: an eighth note, a sixteenth of rest (gate 0.5)
    const auto lateOn = ons(all, 1);
    bool rhythm = true;
    for (std::size_t i = 1; i < lateOn.size(); ++i) if (lateOn[i].t >= 12 * bar) rhythm &= lateOn[i].t - lateOn[i - 1].t == 2 * s16;
    CHECK(rhythm);
    resumes(text, {9, 31}, 20 * bar, 1);

    // listening off: nothing learned until a learn command, then the last bars are taken in at once
    const std::string quiet = R"({ "seed": 3, "tempo": 120, "voices": [
        { "id": "src", "engine": "steps", "channel": 1, "step": "1/8", "gate": 0.5, "pattern": { "pitch": [0, 4, 2, 4], "rhythm": "x" } },
        { "id": "mk", "engine": "markov", "channel": 2, "step": "1/16", "markov": { "order": 1, "from": "src", "listen": false } } ] })";
    Engine q; REQUIRE(q.prepare(parse(quiet), &err));
    renderTo(q, 4 * bar);
    static OutBuffer o; o.clear();
    q.apply(cmdMarkov(1, MarkovOp::Learn, 0, 4), o);
    std::set<int> after;
    for (const auto& n : ons(renderTo(q, 12 * bar), 1)) if (n.t >= 5 * bar) after.insert(n.p % 12);
    CHECK((after == std::set<int>{0, 4, 7}));
    // clearing forgets: the voice's own choice again
    q.apply(cmdMarkov(1, MarkovOp::Clear), o);
    std::set<int> cleared;
    for (const auto& n : ons(renderTo(q, 20 * bar), 1)) if (n.t >= 13 * bar) cleared.insert(n.p % 12);
    CHECK(cleared.size() > 3);
    // listening on from now: learns again
    q.apply(cmdMarkov(1, MarkovOp::Listen, 1), o);
    std::set<int> heard;
    for (const auto& n : ons(renderTo(q, 40 * bar), 1)) if (n.t >= 32 * bar) heard.insert(n.p % 12);
    CHECK((heard == std::set<int>{0, 4, 7}));
}

TEST_CASE("markov: learning from a MIDI file; the Evolution macro moves change") {
    // A tiny file: C4 E4 G4 E4 quarter notes, twice, then a long silence and A4 B4.
    std::vector<uint8_t> trk;
    auto vlq = [&](uint32_t v) { uint8_t b[4]; int n = 0; b[n++] = v & 0x7F; while (v >>= 7) b[n++] = static_cast<uint8_t>(0x80 | (v & 0x7F)); while (n) trk.push_back(b[--n]); };
    uint32_t wait = 0;
    auto note = [&](int p, uint32_t len, uint32_t restAfter) {
        vlq(wait); trk.insert(trk.end(), {0x90, static_cast<uint8_t>(p), 80});
        vlq(len); trk.insert(trk.end(), {0x80, static_cast<uint8_t>(p), 0});
        wait = restAfter;
    };
    for (int r = 0; r < 2; ++r) for (int p : {60, 64, 67, 64}) note(p, 96, 0);
    wait = 96 * 16;
    note(69, 96, 0); note(71, 96, 0);
    vlq(0); trk.insert(trk.end(), {0xFF, 0x2F, 0x00});
    std::vector<uint8_t> f = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96, 'M', 'T', 'r', 'k'};
    const uint32_t L = static_cast<uint32_t>(trk.size());
    f.insert(f.end(), {static_cast<uint8_t>(L >> 24), static_cast<uint8_t>(L >> 16), static_cast<uint8_t>(L >> 8), static_cast<uint8_t>(L)});
    f.insert(f.end(), trk.begin(), trk.end());
    SmfData d; std::string err;
    REQUIRE(readSmf(f, d, &err));
    CHECK_EQ(d.ppq, 96);
    CHECK_EQ(d.notes.size(), 10u);
    const auto lines = smfTopLine(d, -1, -1, 96 * 8);
    REQUIRE(lines.size() == 2);                      // the long silence splits the phrases
    CHECK_EQ(lines[0].size(), 8u);
    CHECK_EQ(lines[1].size(), 2u);
    CHECK(!readSmf(std::vector<uint8_t>{'R', 'I', 'F', 'F'}, d, &err));

    const std::string dir = "/tmp/genseq-markov-test";
    if (std::system(("mkdir -p " + dir).c_str()) != 0) return;
    FILE* fp = std::fopen((dir + "/line.mid").c_str(), "wb"); REQUIRE(fp);
    std::fwrite(f.data(), 1, f.size(), fp); std::fclose(fp);
    fp = std::fopen((dir + "/scene.json").c_str(), "wb"); REQUIRE(fp);
    const char* scene = R"({ "seed": 4, "tempo": 120, "voices": [ { "id": "mk", "engine": "markov", "step": "1/16", "markov": { "order": 1, "learnFile": "line.mid" } } ] })";
    std::fwrite(scene, 1, std::strlen(scene), fp); std::fclose(fp);
    SceneConfig sc;
    REQUIRE(loadSceneFile(dir + "/scene.json", sc, nullptr, &err));
    CHECK_EQ(sc.voices[0].markov.corpus.size(), 10u);
    CHECK_EQ(sc.voices[0].markov.corpus[0].steps, 4);   // a quarter is four sixteenths
    Engine e; REQUIRE(e.prepare(sc, &err));
    std::set<int> pcs;
    for (const auto& n : ons(renderTo(e, 16 * bar), 0)) pcs.insert(n.p % 12);
    CHECK(pcs.count(0) && pcs.count(4) && pcs.count(7));
    CHECK(pcs.size() <= 5);                          // C E G, and A B from the second phrase

    // Evolution down: change falls, so the line settles into a loop
    const char* evo = R"({ "seed": 4, "tempo": 120, "voices": [ { "id": "mk", "engine": "markov", "step": "1/16", "markov": { "order": 1, "change": 0.5, "length": 8,
        "learn": [ { "notes": [0, 1, 2, 3, 4, 3, 2, 1, 0, 2, 4, 1, 3], "durations": [1,1,1,1,1,1,1,1,1,1,1,1,1] } ] } } ] })";
    Engine m; REQUIRE(m.prepare(parse(evo), &err));
    static OutBuffer o; o.clear();
    m.apply(cmdSetMacro(Macro::Evolution, 0.0), o);
    const auto lp = ons(renderTo(m, 12 * bar), 0);
    bool loops = true;
    for (std::size_t i = 8; i < lp.size(); ++i) if (lp[i].t >= 2 * bar) loops &= lp[i].p == lp[i - 8].p;
    CHECK(loops);
}

TEST_CASE("cellular: rule 90 from one cell draws Sierpinski's triangle, one generation a cycle") {
    const std::string text = R"({ "seed": 1, "tempo": 120, "voices": [ { "id": "ca", "engine": "cellular", "step": "1/16",
        "cellular": { "rule": 90, "width": 16, "reseed": false } } ] })";
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(text), &err));
    const auto on = ons(renderTo(e, 4 * bar), 0);
    std::vector<std::set<int>> gens(4);
    for (const auto& n : on) gens[static_cast<std::size_t>(n.t / bar)].insert(static_cast<int>((n.t % bar) / s16));
    CHECK((gens[0] == std::set<int>{8}));
    CHECK((gens[1] == std::set<int>{7, 9}));
    CHECK((gens[2] == std::set<int>{6, 10}));
    CHECK((gens[3] == std::set<int>{5, 7, 9, 11}));
    // the neighbourhood picks the degree: a lone cell (010 = 2) is degree 2, E
    CHECK_EQ(on[0].p % 12, 4);
    resumes(text, {5, 22}, 16 * bar, 0);
}

TEST_CASE("cellular: life plays columns as chords; a blinker alternates; a dead or repeating world reseeds") {
    const std::string blink = R"({ "seed": 1, "tempo": 120, "voices": [ { "id": "ca", "engine": "cellular", "step": "1/16", "mono": false,
        "cellular": { "type": "life", "width": 8, "rows": 5, "wrap": false, "reseed": false, "start": ["........", "...x....", "...x....", "...x....", "........"] } } ] })";
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(blink), &err));
    const auto on = ons(renderTo(e, bar / 2 * 4), 0);   // width 8 sixteenths: a cycle is half a bar
    std::vector<std::map<int, int>> cyc(4);               // step → notes
    for (const auto& n : on) ++cyc[static_cast<std::size_t>(n.t / (bar / 2))][static_cast<int>((n.t % (bar / 2)) / s16)];
    CHECK((cyc[0] == std::map<int, int>{{3, 3}}));      // vertical: one column, a three-note chord
    CHECK((cyc[1] == std::map<int, int>{{2, 1}, {3, 1}, {4, 1}}));   // horizontal: three steps, one note each
    CHECK((cyc[2] == cyc[0]));
    // the same blinker with reseeding: the repeat is noticed and the world starts afresh
    std::string re = blink; re.replace(re.find("\"reseed\": false"), 15, "\"reseed\": true ");
    Engine r; REQUIRE(r.prepare(parse(re), &err));
    renderTo(r, 6 * bar);
    CHECK(r.voice(0).caReseeds > 0);
    // rule 0 kills everything at once; it reseeds and keeps playing
    Engine z; REQUIRE(z.prepare(parse(R"({ "seed": 1, "tempo": 120, "voices": [ { "id": "ca", "engine": "cellular", "step": "1/16",
        "cellular": { "rule": 0, "width": 16, "start": "random", "density": 0.5 } } ] })"), &err));
    const auto zo = ons(renderTo(z, 8 * bar), 0);
    int late = 0; for (const auto& n : zo) late += n.t >= 4 * bar;
    CHECK(late > 0);
    resumes(re, {7, 19}, 12 * bar, 0);
    // errors
    SceneConfig sc; Json j;
    REQUIRE(Json::parse(R"({ "voices": [ { "id": "ca", "engine": "cellular", "cellular": { "rule": 300 } } ] })", j, &err));
    CHECK(!parseScene(j, sc, &err));
    REQUIRE(Json::parse(R"({ "voices": [ { "id": "ca", "engine": "cellular", "cellular": { "start": "..o.." } } ] })", j, &err));
    CHECK(!parseScene(j, sc, &err));
}

TEST_CASE("record: what a voice sounded becomes another voice's pattern, chords and lengths kept; recall undoes it") {
    const std::string text = R"({ "seed": 2, "tempo": 120, "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "mono": false, "gate": 0.5,
          "pattern": { "pitch": [0, [0, 4], 2, 5], "rhythm": "x.x.x---..x.x..." } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/16", "mono": false, "pattern": { "pitch": [0], "rhythm": "." } } ] })";
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(text), &err));
    auto all = renderTo(e, 2 * bar);
    static OutBuffer o; o.clear();
    e.apply(cmdRecordPattern(1, 0, 1), o);
    const auto rest = renderTo(e, 5 * bar);
    all.insert(all.end(), rest.begin(), rest.end());
    // A's pitches and rhythm have different lengths, so its bars differ: B repeats the recorded bar (bar 2)
    auto notesIn = [&](int ch, MusicalTime from) {
        std::map<std::pair<MusicalTime, int>, MusicalTime> len, start;   // (onset in bar, pitch) → length
        for (const auto& x : all) {
            if ((x.status & 15) != ch || x.time < from) continue;
            const int kind = x.status & 0xF0;
            if (kind == 0x90 && x.d2 > 0 && x.time < from + bar) start[{x.time - from, x.d1}] = x.time;
            else if (kind == 0x80 || kind == 0x90)
                for (auto& [k, t0] : start) if (k.second == x.d1 && !len.count(k) && t0 <= x.time) len[k] = x.time - t0;
        }
        return len;
    };
    const auto a = notesIn(0, bar), b = notesIn(1, 3 * bar);
    CHECK(a.size() >= 5);
    CHECK(a == b);                                    // same onsets, pitches and lengths, the chord and the tied note included
    bool tied = false;
    for (const auto& [k, l] : a) tied |= k.first == 4 * s16 && l == 2 * s16;   // x--- at gate 0.5
    CHECK(tied);
    // recall: the pattern before comes back (silent)
    e.apply({CommandType::Recall, 1, 0, 0, 0}, o);
    int after = 0;
    for (const auto& n : ons(renderTo(e, 8 * bar), 1)) after += n.t >= 6 * bar;
    CHECK_EQ(after, 0);
    // a voice records the take it is playing
    Engine t; REQUIRE(t.prepare(parse(text), &err));
    renderTo(t, 2 * bar);
    t.apply(cmdTake(0, 1), o);
    renderTo(t, 4 * bar);
    t.apply(cmdRecordPattern(0, -1, 1), o);
    CHECK(!t.voice(0).takePlaying);
    const auto tr = ons(renderTo(t, 7 * bar), 0);
    int inBar6 = 0; for (const auto& n : tr) inBar6 += n.t >= 5 * bar && n.t < 6 * bar;
    CHECK(inBar6 > 0);
}
