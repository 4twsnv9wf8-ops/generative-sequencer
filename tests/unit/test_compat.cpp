// Compatibility fixtures (docs/STARTING_POINTS.md §12): the app's pieces, played as it plays them.
//
// tests/golden/ensemble/ holds pieces kept from the app (`<name>.piece.json`) and, for each piece and section, a
// tape: every call the app made to the engine after loading its scene fresh (Sequencer.tape, written by the app's
// `-fixtures` harness). Each tape is replayed here into a host of its own and played for 64 bars; every MIDI message
// (time, port, bytes) is hashed and compared with tests/golden/ensemble.txt. A change that alters what a saved piece
// plays fails here. Set GENSEQ_UPDATE_GOLDEN=1 to accept a change, and say why in docs/STARTING_POINTS.md.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "genseq/json.hpp"
#include "test.hpp"

namespace {

struct Hash {
    uint64_t h = 1469598103934665603ull;
    void mix(uint64_t x) { for (int k = 0; k < 8; ++k) { h ^= (x >> (8 * k)) & 0xFF; h *= 1099511628211ull; } }
};

// One tape line applied to the host (gs_host_tape, the same the full score uses). Returns false if the line is not
// understood or the call fails.
bool apply(gs_host* h, const std::string& line, std::string& why) {
    char err[512] = {0};
    const bool ok = gs_host_tape(h, line.c_str(), err, sizeof err) == 1;
    if (!ok) why = err;
    return ok;
}

void sink(void* ctx, const gs_midi* events, int count) {
    auto* out = static_cast<std::vector<gs_midi>*>(ctx);
    out->insert(out->end(), events, events + count);
}

}  // namespace

TEST_CASE("compatibility: the app's pieces play as they did (set GENSEQ_UPDATE_GOLDEN=1 to accept changes)") {
    namespace fs = std::filesystem;
    const std::string root = std::string(GENSEQ_SOURCE_DIR) + "/tests/golden";
    std::error_code ec;
    std::vector<std::string> tapes;
    for (const auto& e : fs::directory_iterator(root + "/ensemble", ec))
        if (e.path().extension() == ".tape") tapes.push_back(e.path().stem().string());
    std::sort(tapes.begin(), tapes.end());
    CHECK(tapes.size() >= 20);

    std::map<std::string, std::string> stored, now;
    { std::ifstream f(root + "/ensemble.txt"); std::string n, x; while (f >> n >> x) stored[n] = x; }
    const bool update = std::getenv("GENSEQ_UPDATE_GOLDEN") != nullptr;

    for (const auto& name : tapes) {
        gs_host* h = gs_host_create();
        std::ifstream f(root + "/ensemble/" + name + ".tape");
        std::string line, why;
        bool ok = true;
        int n = 0;
        std::vector<gs_midi> out;
        const uint64_t t0 = 1000000;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            if (!apply(h, line, why)) { std::printf("  %s line %d: %s %s\n", name.c_str(), n + 1, line.substr(0, 12).c_str(), why.c_str()); ok = false; }
            if (line.rfind("load", 0) == 0 || line.rfind("reload", 0) == 0) gs_host_process(h, t0, sink, &out);   // as the app's render thread would
            ++n;
        }
        CHECK(ok);
        CHECK(n > 0);
        out.clear();
        uint64_t ns = t0;
        gs_host_process(h, ns, sink, &out);
        gs_host_play(h);
        gs_host_process(h, ns, sink, &out);
        gs_snapshot snap{};
        gs_host_snapshot(h, &snap);
        const double bpm = snap.bpm > 0 ? snap.bpm : 80;
        const double barNs = 60e9 / bpm * std::max(1, static_cast<int>(snap.beats_per_bar));
        const uint64_t end = t0 + static_cast<uint64_t>(barNs * 64);
        while (ns < end) { ns += 4000000; gs_host_process(h, ns, sink, &out); }
        gs_host_destroy(h);
        Hash x;
        int notes = 0;
        for (const auto& m : out) {
            if (m.host_ns >= end) continue;
            x.mix(m.host_ns - t0); x.mix(m.port); x.mix(m.len);
            for (int k = 0; k < m.len && k < 3; ++k) x.mix(m.bytes[k]);
            if ((m.bytes[0] & 0xF0) == 0x90 && m.bytes[2] > 0) ++notes;
        }
        CHECK(notes > 0);
        char buf[24];
        std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(x.h));
        now[name] = buf;
        if (!update) {
            if (!stored.count(name)) std::printf("  no golden hash for %s (run with GENSEQ_UPDATE_GOLDEN=1)\n", name.c_str());
            else if (stored[name] != buf) std::printf("  %s plays differently (%d notes)\n", name.c_str(), notes);
            CHECK(stored.count(name) && stored[name] == buf);
        }
    }
    if (update) {
        std::ofstream f(root + "/ensemble.txt");
        for (auto& [n, x] : now) f << n << " " << x << "\n";
        std::printf("  ensemble hashes written (%zu)\n", now.size());
    }
}

// Harmony by section (docs/SECTION_HARMONY.md), on the app's own scenes: 10-sections holds A (the piece's chords,
// i VI iv v, two bars each), B (its own: i VII) and C (one chord, the tonic below). A section change is played as the
// app plays one: the next section's scene handed over while playing, landing at the bar line, then the calls the app
// makes on arrival (its tape after the load). A chord edit is played as the app plays one: the scene alone.
namespace {
constexpr uint64_t kT0 = 1000000;
std::vector<std::string> tapeOf(const std::string& name) {
    std::ifstream f(std::string(GENSEQ_SOURCE_DIR) + "/tests/golden/ensemble/" + name + ".tape");
    std::vector<std::string> v;
    for (std::string l; std::getline(f, l);) if (!l.empty()) v.push_back(l);
    return v;
}
struct Note { uint64_t ns; int key; bool on; };
struct Player {
    gs_host* h = gs_host_create();
    std::vector<gs_midi> out;
    uint64_t ns = kT0;
    double bar = 0;
    explicit Player(const std::vector<std::string>& tape) {
        std::string why;
        for (const auto& l : tape) {
            if (!apply(h, l, why)) std::printf("  tape line: %s %s\n", l.substr(0, 12).c_str(), why.c_str());
            if (l.rfind("load", 0) == 0) gs_host_process(h, kT0, sink, &out);
        }
        out.clear();
        gs_host_process(h, ns, sink, &out);
        gs_host_play(h);
        gs_host_process(h, ns, sink, &out);
        gs_snapshot s{};
        gs_host_snapshot(h, &s);
        bar = 60e9 / (s.bpm > 0 ? s.bpm : 80) * std::max(1, static_cast<int>(s.beats_per_bar));
    }
    ~Player() { gs_host_destroy(h); }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    uint64_t at(double bars) const { return kT0 + static_cast<uint64_t>(bar * bars); }
    void to(double bars) { const uint64_t end = at(bars); while (ns < end) { ns += 4000000; gs_host_process(h, ns, sink, &out); } }
    void hand(const std::string& json) {
        char err[256] = {};
        CHECK(gs_host_change_json(h, json.c_str(), -1, err, sizeof err) == 1);
        to(std::floor(static_cast<double>(ns - kT0) / bar) + 1.05);    // landed at the next bar line
    }
    // a section, as the app brings one: its scene, then (once it has landed) every call it makes on arrival
    void section(const std::vector<std::string>& tape) {
        hand(tape[0].substr(5));
        std::string why;
        for (std::size_t i = 1; i < tape.size(); ++i) CHECK(apply(h, tape[i], why));
    }
    // a chord edit, as the app makes one (rebuild): the scene alone
    void edit(const std::vector<std::string>& tape) { hand(tape[0].substr(5)); }
    // a chord edit with D3: the written chords go on from where they are
    void editInPlace(const std::string& json) {
        char err[256] = {};
        CHECK(gs_host_edit_json(h, json.c_str(), err, sizeof err) == 1);
        to(std::floor(static_cast<double>(ns - kT0) / bar) + 1.05);
    }
    std::vector<Note> notes(int ch, double from, double to_, bool offs = false) const {
        std::vector<Note> v;
        for (const auto& m : out) {
            const int st = m.bytes[0] & 0xF0;
            const bool on = st == 0x90 && m.bytes[2] > 0, off = st == 0x80 || (st == 0x90 && m.bytes[2] == 0);
            if ((on || (offs && off)) && (m.bytes[0] & 0x0F) + 1 == ch && m.host_ns >= at(from) && m.host_ns < at(to_))
                v.push_back({m.host_ns, m.bytes[1], on});
        }
        return v;
    }
    int lowest(int ch, int b) const {
        int lo = 128;
        for (const auto& n : notes(ch, b, b + 1)) lo = std::min(lo, n.key);
        return lo;
    }
};
std::vector<uint64_t> times(const std::vector<Note>& v) { std::vector<uint64_t> t; for (auto& n : v) t.push_back(n.ns); return t; }
// channels in the 10-sections scene: 1 melody, 2 Chords, 3 Ostinato, 4 Phase, 15 Pulse
}  // namespace

TEST_CASE("section harmony: a section with other chords brings them from its first chord, at the bar line") {
    const auto A = tapeOf("10-sections-1"), B = tapeOf("10-sections-2");
    REQUIRE(A.size() > 1 && B.size() > 1);
    Player same(A), moved(A);
    same.to(12);
    moved.to(3.5);
    moved.section(B);                                                  // B from bar 4
    moved.to(12);
    // the Chords player strikes each chord at its start (two bars each); its lowest note is the root
    CHECK_EQ(same.lowest(2, 4) % 12, 2);                               // A goes on: iv (D)
    CHECK_EQ(moved.lowest(2, 4) % 12, 9);                              // B: i (A), from its start
    CHECK_EQ(moved.lowest(2, 6) % 12, 7);                              // then VII (G)
    CHECK_EQ(moved.lowest(2, 8) % 12, 9);                              // and round again
    CHECK_EQ(moved.lowest(2, 10) % 12, 7);
}

TEST_CASE("section harmony: tones the chords share are held through the boundary, not struck again") {
    const auto A = tapeOf("10-sections-1"), B = tapeOf("10-sections-2");
    Player p(A);
    p.to(3.5);
    p.section(B);                                                      // VI (F A C), then B's i (A C E) at bar 4
    p.to(6);
    // A4 and C5 sound from bar 0 (i), through VI, into B's i: no release, no new strike, around the boundary
    bool struckBefore57 = false, struckBefore60 = false;
    for (auto& n : p.notes(2, 0, 1)) { struckBefore57 |= n.key == 57; struckBefore60 |= n.key == 60; }
    CHECK(struckBefore57);
    CHECK(struckBefore60);
    for (auto& n : p.notes(2, 1, 6, true)) CHECK(n.key != 57 && n.key != 60);
    // what changes is struck: the bass A and the E
    std::vector<int> at4;
    for (auto& n : p.notes(2, 4, 5)) at4.push_back(n.key % 12);
    CHECK(std::find(at4.begin(), at4.end(), 4) != at4.end());
}

TEST_CASE("section harmony: other chords at a section change start no process again (against the same change without them)") {
    // the section change itself re-sends each line on arrival (a separate matter, docs/SECTION_HARMONY.md); here
    // the same change with A's chords is the measure: other chords change only what follows the chords
    const auto A = tapeOf("10-sections-1"), B = tapeOf("10-sections-2");
    Player kept(A), moved(A);
    kept.to(3.5); kept.section(A); kept.to(12);
    moved.to(3.5); moved.section(B); moved.to(12);
    for (int ch : {1, 3, 4, 15}) {
        CHECK(!kept.notes(ch, 4, 12).empty());
        CHECK(times(kept.notes(ch, 4, 12)) == times(moved.notes(ch, 4, 12)));   // the same rhythm, note for note
    }
    // and what follows the chords follows them: the Pulse and the Ostinato on B's VII (G), not A's v (E)
    CHECK_EQ(moved.notes(15, 6, 7)[0].key % 12, 7);
    CHECK_EQ(kept.notes(15, 6, 7)[0].key % 12, 4);
}

TEST_CASE("section harmony: a chord edit while playing leaves every line where it was") {
    // the app's chord edit hands over the scene alone: the melody, the phasing voice, the Ostinato and the Pulse go
    // on exactly; only the chords and what follows them change
    const auto A = tapeOf("10-sections-1"), B = tapeOf("10-sections-2");
    Player same(A), edited(A);
    same.to(12);
    edited.to(3.5); edited.edit(B); edited.to(12);
    for (int ch : {1, 3, 4, 15}) {
        CHECK(!same.notes(ch, 4, 12).empty());
        CHECK(times(same.notes(ch, 4, 12)) == times(edited.notes(ch, 4, 12)));
    }
    std::vector<int> before, after;                                    // the line itself: the same degrees (the melody)
    for (auto& n : same.notes(1, 0, 4)) before.push_back(n.key);
    for (auto& n : edited.notes(1, 0, 4)) after.push_back(n.key);
    CHECK(before == after);
}

TEST_CASE("section harmony: a section of one chord over the tonic holds it; A comes back from its first chord") {
    const auto A = tapeOf("10-sections-1"), C = tapeOf("10-sections-3"), A2 = tapeOf("10-sections-4");
    REQUIRE(A.size() > 1 && C.size() > 1 && A2.size() > 1);
    CHECK(A == A2);                                                    // A again is A: the piece's chords, unchanged
    Player p(A);
    p.to(5.5);
    p.section(C);                                                      // C from bar 6: one chord, four bars
    p.to(13.5);
    for (int b = 6; b < 14; ++b) {                                     // nothing but the tonic below, all through C
        for (auto& n : p.notes(2, b, b + 1)) CHECK(n.key % 12 == 9 || n.key % 12 == 0 || n.key % 12 == 4);
        for (auto& n : p.notes(15, b, b + 1)) CHECK_EQ(n.key % 12, 9);  // the Pulse on its root
    }
    p.section(A2);                                                     // A again from bar 14
    p.to(20);
    CHECK_EQ(p.lowest(2, 14), 128);                                    // i, from the start: C's chord already, so held, not struck
    CHECK_EQ(p.lowest(2, 16) % 12, 5);                                 // VI (F)
    CHECK_EQ(p.lowest(2, 18) % 12, 2);                                 // iv (D)
    CHECK(!p.notes(1, 6, 20).empty());                                 // the melody went on throughout
}

namespace {
std::string replaced(std::string s, const std::string& a, const std::string& b) {
    const auto k = s.find(a);
    CHECK(k != std::string::npos);
    if (k != std::string::npos) s.replace(k, a.size(), b);
    return s;
}
}  // namespace

TEST_CASE("section harmony (D3): a chord edited while the progression plays leaves it where it is") {
    const auto A = tapeOf("10-sections-1");
    const std::string a = A[0].substr(5);
    const std::string vToVII = replaced(a, R"({"chord":"5","duration":"8 beats"})", R"({"chord":"7","duration":"8 beats"})");
    Player same(A), kept(A), restarted(A);
    same.to(12);
    kept.to(4.5); kept.editInPlace(vToVII); kept.to(12);              // during iv (bars 4–5): its last chord made VII
    restarted.to(4.5); restarted.edit({"load " + vToVII}); restarted.to(12);   // the same scene handed over as a new one
    CHECK_EQ(kept.lowest(2, 5), 128);                                  // iv goes on: nothing struck at the edit
    CHECK_EQ(kept.lowest(2, 6) % 12, 7);                               // then the edited chord, VII (G), in its place
    CHECK_EQ(kept.lowest(2, 8) % 12, 9);                               // and round to i
    CHECK_EQ(restarted.lowest(2, 5) % 12, 9);                          // without D3: from the first chord at the bar line
    for (int ch : {1, 3, 4, 15}) {                                     // every line where it was
        CHECK(!same.notes(ch, 4, 12).empty());
        CHECK(times(same.notes(ch, 4, 12)) == times(kept.notes(ch, 4, 12)));
    }
}

TEST_CASE("section harmony (D3): a chord shortened past where it has reached gives way to the next at the bar line") {
    const auto A = tapeOf("10-sections-1");
    const std::string shorter = replaced(A[0].substr(5), R"({"chord":"4","duration":"8 beats"})", R"({"chord":"4","duration":"4 beats"})");
    Player p(A);
    p.to(4.5); p.editInPlace(shorter); p.to(11);                      // iv began at bar 4; one bar now, so over at 5
    CHECK_EQ(p.lowest(2, 5) % 12, 4);                                  // v (E) at once, at the bar line
    CHECK_EQ(p.lowest(2, 7) % 12, 9);                                  // i two bars on
    CHECK_EQ(p.lowest(2, 9) % 12, 5);                                  // then VI (i keeps its two bars)
}

TEST_CASE("section harmony (D3): a section with chords of its own still begins at its first chord") {
    const auto A = tapeOf("10-sections-1"), B = tapeOf("10-sections-2");
    Player p(A);
    p.to(4.5); p.section(B); p.to(8);                                  // B lands at bar 5, mid A's iv
    CHECK_EQ(p.lowest(2, 5) % 12, 9);                                  // i, B's first
    CHECK_EQ(p.lowest(2, 7) % 12, 7);                                  // VII
}

// The full score (docs/FORM.md, "The full score"): the sections of a kept piece, from the app's own tapes, played
// offline one after the other and written as MusicXML, every part.
namespace {
std::string readTape(const std::string& name) {
    std::ifstream f(std::string(GENSEQ_SOURCE_DIR) + "/tests/golden/ensemble/" + name + ".tape");
    std::stringstream b;
    b << f.rdbuf();
    return b.str();
}
std::size_t count(const std::string& s, const std::string& what) {
    std::size_t n = 0;
    for (std::size_t i = s.find(what); i != std::string::npos; i = s.find(what, i + what.size())) ++n;
    return n;
}
std::string scoreOf(const std::vector<std::string>& tapes, const std::vector<const char*>& names, const std::vector<int>& bars, bool layout = false) {
    std::vector<const char*> t;
    for (const auto& s : tapes) t.push_back(s.c_str());
    const int channels[] = {1, 2, 3, 4, 15};
    const char* parts[] = {"Melody", "Chords", "Ostinato", "Phase", "Pulse"};
    char err[256] = {0};
    char* x = (layout ? gs_render_score_layout : gs_render_score)(t.data(), names.data(), bars.data(), static_cast<int>(t.size()), channels, parts, 5, err, sizeof err);
    if (!x) { std::printf("  gs_render_score: %s\n", err); return {}; }
    std::string s(x);
    gs_free(x);
    return s;
}
}  // namespace

TEST_CASE("full score: every part through every section, as played") {
    std::vector<std::string> tapes;
    for (int k = 1; k <= 4; ++k) tapes.push_back(readTape("10-sections-" + std::to_string(k)));
    const std::string s = scoreOf(tapes, {"A", "B", "C", "A"}, {8, 8, 8, 8});
    REQUIRE(!s.empty());
    if (const char* o = std::getenv("GENSEQ_SCORE_OUT")) { std::ofstream f(o); f << s; }   // to look at it
    const std::size_t parts = count(s, "<score-part ");
    CHECK(parts >= 4);                                             // the players heard (a silent one is left out)
    CHECK_EQ(count(s, "<measure "), parts * 32);                    // four sections of eight bars, in every part
    CHECK_EQ(count(s, "<measure "), count(s, "</measure>"));
    CHECK_EQ(count(s, "<rehearsal>"), std::size_t{4});              // a mark at each section, on the top part
    CHECK(s.find("<rehearsal>C</rehearsal>") != std::string::npos);
    CHECK_EQ(count(s, "<key>"), parts);                             // one key throughout: written once a part
    CHECK(count(s, "<chord/>") > 0);                                // the Chords player's chords, as chords
    CHECK_EQ(count(s, "<tie type=\"start\"/>"), count(s, "<tie type=\"stop\"/>"));   // every tie arrives
    CHECK(s.find("<part-name>Chords</part-name>") != std::string::npos);
    CHECK(scoreOf(tapes, {"A", "B", "C", "A"}, {8, 8, 8, 8}) == s);   // the same piece, the same score

    // every note heard is written: the notes struck in the score, against the note-ons of the same sections
    std::size_t heard = 0;
    for (const auto& tape : tapes) {
        gs_host* h = gs_host_create();
        std::vector<gs_midi> out;
        const uint64_t t0 = 1000000;
        std::istringstream lines(tape);
        std::string line, why;
        while (std::getline(lines, line)) {
            if (line.empty()) continue;
            apply(h, line, why);
            if (line.rfind("load", 0) == 0) gs_host_process(h, t0, sink, &out);
        }
        out.clear();
        uint64_t ns = t0;
        gs_host_process(h, ns, sink, &out);
        gs_host_play(h);
        gs_host_process(h, ns, sink, &out);
        gs_snapshot snap{};
        gs_host_snapshot(h, &snap);
        const uint64_t end = t0 + static_cast<uint64_t>(60e9 / snap.bpm * snap.beats_per_bar * 8);
        while (ns < end) { ns += 4000000; gs_host_process(h, ns, sink, &out); }
        gs_host_destroy(h);
        for (const auto& m : out) {
            const int ch = (m.bytes[0] & 0x0F) + 1;
            if (m.host_ns < end && (m.bytes[0] & 0xF0) == 0x90 && m.bytes[2] > 0 && (ch <= 4 || ch == 15)) ++heard;
        }
    }
    std::size_t struck = 0;
    for (std::size_t i = s.find("<note>"); i != std::string::npos; i = s.find("<note>", i + 6)) {
        const std::size_t e = s.find("</note>", i);
        const std::string n = s.substr(i, e - i);
        if (n.find("<pitch>") != std::string::npos && n.find("<tie type=\"stop\"/>") == std::string::npos) ++struck;
    }
    std::printf("  full score: %zu parts, %zu notes heard, %zu struck in the score\n", parts, heard, struck);
    CHECK(heard > 0);
    CHECK(struck <= heard);                                         // two of a pitch on one sixteenth are written once
    CHECK(struck * 100 >= heard * 95);
}

TEST_CASE("full score: a section in another key and meter is marked where it changes") {
    // the chords piece (9); the pulse piece (7) moved to E minor in 3/4 at 120; then the first again
    auto swap = [](std::string s, const std::string& a, const std::string& b) {
        for (std::size_t i = s.find(a); i != std::string::npos; i = s.find(a, i + b.size())) s.replace(i, a.size(), b);
        return s;
    };
    std::string other = readTape("7-pulse-0");
    other = swap(swap(swap(other, "\"beatsPerBar\":4", "\"beatsPerBar\":3"), "\"tonic\":\"A\"", "\"tonic\":\"E\""), "\"tempo\":80", "\"tempo\":120");
    const std::vector<std::string> tapes = {readTape("9-chords-0"), other, readTape("9-chords-0")};
    const std::string s = scoreOf(tapes, {"I", "II", "I"}, {4, 4, 4});
    REQUIRE(!s.empty());
    CHECK_EQ(count(s, "<rehearsal>"), std::size_t{3});
    CHECK(s.find("<rehearsal>II</rehearsal>") != std::string::npos);
    const std::size_t parts = count(s, "<score-part ");
    CHECK_EQ(count(s, "<measure "), parts * 12);
    CHECK_EQ(count(s, "<key><fifths>1</fifths>"), parts);          // into E minor at II, in every part
    CHECK_EQ(count(s, "<key><fifths>0</fifths>"), parts * 2);      // A minor at the start, and back at I
    CHECK_EQ(count(s, "<time><beats>3</beats>"), parts);
    CHECK_EQ(count(s, "<per-minute>"), std::size_t{3});             // 80, 120, 80: on the top part
    CHECK(s.find("<per-minute>120</per-minute>") != std::string::npos);
}

TEST_CASE("full score, laid out to be drawn: the same score the MusicXML writes") {
    std::vector<std::string> tapes;
    for (int k = 1; k <= 4; ++k) tapes.push_back(readTape("10-sections-" + std::to_string(k)));
    const std::string xml = scoreOf(tapes, {"A", "B", "C", "A"}, {8, 8, 8, 8});
    const std::string js = scoreOf(tapes, {"A", "B", "C", "A"}, {8, 8, 8, 8}, true);
    REQUIRE(!xml.empty());
    REQUIRE(!js.empty());
    genseq::Json j;
    std::string why;
    REQUIRE(genseq::Json::parse(js, j, &why));
    CHECK_EQ(j.get("sections")->size(), std::size_t{4});
    CHECK((*j.get("sections"))[2].get("name")->asString() == "C");
    const genseq::Json& ms = *j.get("measures");
    const genseq::Json& parts = *j.get("parts");
    CHECK_EQ(ms.size(), std::size_t{32});
    CHECK_EQ(parts.size(), count(xml, "<score-part "));
    CHECK_EQ(parts.size() * ms.size(), count(xml, "<measure "));
    CHECK_EQ(ms[0][7].asInt(), 1);                                      // the key and time written at the start
    CHECK_EQ(ms[0][8].asInt(), 1);
    CHECK_EQ(ms[8][6].asInt(), 1);                                      // B's first bar
    CHECK_EQ(ms[8][5].asInt(), 1);
    std::size_t notes = 0, ties = 0, stacc = 0, chords = 0, staves = 0;
    for (const auto& p : parts.items())
        for (const auto& st : p.get("staves")->items()) {
            ++staves;
            for (const auto& ev : st.get("events")->items()) {
                const auto& ns = ev[8];
                if (ns.size() > 1) chords += ns.size() - 1;
                for (const auto& n : ns.items()) { ++notes; ties += static_cast<std::size_t>(n[5].asInt()); stacc += static_cast<std::size_t>(n[7].asInt() != 0); }
            }
        }
    CHECK_EQ(notes, count(xml, "<pitch>"));                             // every note the file writes, here too
    CHECK_EQ(chords, count(xml, "<chord/>"));
    CHECK_EQ(ties, count(xml, "<tie type=\"start\"/>"));
    CHECK_EQ(stacc, count(xml, "<staccato/>"));
    CHECK(staves >= parts.size());
}
