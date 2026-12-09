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
#include "test.hpp"

namespace {

struct Hash {
    uint64_t h = 1469598103934665603ull;
    void mix(uint64_t x) { for (int k = 0; k < 8; ++k) { h ^= (x >> (8 * k)) & 0xFF; h *= 1099511628211ull; } }
};

int fromHex(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

// One tape line applied to the host. Returns false if the line is not understood or the call fails.
bool apply(gs_host* h, const std::string& line, std::string& why) {
    std::istringstream in(line);
    std::string op;
    in >> op;
    char err[512] = {0};
    if (op == "load" || op == "reload") {
        std::string json = line.substr(op.size() + 1);
        int ok = op == "load" ? gs_host_load_json(h, json.c_str(), err, sizeof err) : gs_host_reload_json(h, json.c_str(), err, sizeof err);
        if (!ok) why = err;
        return ok == 1;
    }
    if (op == "phrase") {
        int v, when, inPlace;
        in >> v >> when >> inPlace;
        gs_phrase p{};
        int count, kind, character;
        in >> count >> p.length >> p.bar >> kind >> character >> p.shape >> p.surface;
        p.count = static_cast<uint16_t>(count);
        p.kind = static_cast<uint8_t>(kind);
        p.character = static_cast<uint8_t>(character);
        for (int i = 0; i < count && i < GS_PHRASE_NOTES; ++i) {
            int degree, alter, vel, gate;
            in >> degree >> alter >> vel >> gate >> p.notes[i].at >> p.notes[i].len;
            p.notes[i].degree = static_cast<int16_t>(degree);
            p.notes[i].alter = static_cast<int8_t>(alter);
            p.notes[i].vel = static_cast<uint8_t>(vel);
            p.notes[i].gate = static_cast<uint16_t>(gate);
        }
        return (inPlace ? gs_host_voice_set_phrase_in_place(h, v, &p, when) : gs_host_voice_set_phrase(h, v, &p, when)) == 1;
    }
    if (op == "ostinato") {
        int v, when;
        std::string hex;
        in >> v >> when >> hex;
        gs_ostinato o{};
        if (hex.size() != 2 * sizeof o) { why = "ostinato size"; return false; }
        auto* b = reinterpret_cast<uint8_t*>(&o);
        for (size_t i = 0; i < sizeof o; ++i) b[i] = static_cast<uint8_t>(fromHex(hex[2 * i]) * 16 + fromHex(hex[2 * i + 1]));
        return gs_host_voice_set_ostinato(h, v, &o, when) == 1;
    }
    if (op == "chords") {
        int v, chordVoice, slot, withPhrase, n;
        in >> v >> chordVoice >> slot >> withPhrase >> n;
        std::vector<int8_t> roots;
        for (int i = 0; i < n; ++i) { int r; in >> r; roots.push_back(static_cast<int8_t>(r)); }
        gs_host_voice_chords(h, v, chordVoice, slot, roots.empty() ? nullptr : roots.data(), n, withPhrase);
        return true;   // following the key alone answers 0 when there is nothing to follow: as in the app, not a failure
    }
    if (op == "select") {
        int q;
        in >> q;
        std::string symbol;
        in >> symbol;
        gs_host_harmony_select(h, symbol.c_str(), q);
        return true;
    }
    double a = 0, b = 0, c = 0, d = 0;
    in >> a >> b >> c >> d;
    int ia = static_cast<int>(a), ib = static_cast<int>(b), ic = static_cast<int>(c), id = static_cast<int>(d);
    if (op == "tempo") gs_host_set_tempo(h, a);
    else if (op == "macro") gs_host_set_macro(h, ia, b);
    else if (op == "lfo") gs_host_macro_lfo(h, ia, ib, c, d);
    else if (op == "autolane") gs_host_auto_lane(h, ia, ib);
    else if (op == "mute") gs_host_mute(h, ia, ib);
    else if (op == "voice") gs_host_voice_set(h, ia, ib, ic);
    else if (op == "phase") gs_host_voice_phase(h, ia, ib, ic);
    else if (op == "pattern") gs_host_voice_pattern(h, ia, ib);
    else if (op == "lock") gs_host_voice_lock(h, ia, ib, ic);
    else if (op == "follow") gs_host_voice_follow(h, ia, ib);
    else if (op == "pulses") gs_host_voice_pulses(h, ia, ib);
    else if (op == "motiflock") gs_host_voice_motif_lock(h, ia, ib);
    else if (op == "markov") gs_host_voice_markov(h, ia, ib, ic, id);
    else if (op == "gravity") gs_host_set_gravity(h, a);
    else if (op == "chromaticism") gs_host_set_chromaticism(h, a);
    else if (op == "tension") gs_host_set_harmony_tension(h, a);
    else if (op == "rate") gs_host_set_harmony_rate(h, a);
    else if (op == "budget") gs_host_set_tension_budget(h, a);
    else if (op == "key") gs_host_set_key(h, ia, ib, ic);
    else if (op == "harmony") gs_host_harmony(h, ia, ib);
    else { why = "unknown op " + op; return false; }
    return true;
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
