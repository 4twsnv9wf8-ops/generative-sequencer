// Compatibility fixtures (docs/STARTING_POINTS.md §12): the app's pieces, played as it plays them.
//
// tests/golden/ensemble/ holds pieces kept from the app (`<name>.piece.json`) and, for each piece and section, a
// tape: every call the app made to the engine after loading its scene fresh (Sequencer.tape, written by the app's
// `-fixtures` harness). Each tape is replayed here into a host of its own and played for 64 bars; every MIDI message
// (time, port, bytes) is hashed and compared with tests/golden/ensemble.txt. A change that alters what a saved piece
// plays fails here. Set GENSEQ_UPDATE_GOLDEN=1 to accept a change, and say why in docs/STARTING_POINTS.md.

#include <algorithm>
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
