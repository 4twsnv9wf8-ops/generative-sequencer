// genseq-render — render a scene offline to a Standard MIDI File and an event log.
//
//   genseq-render scene.json [--minutes M | --bars N] [-o out.mid] [--log events.txt]
//                 [--seed S] [--state state.json] [--window 1/96] [--ppq 960]
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <map>
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"

using namespace genseq;

static std::string noteName(int m) {
    static const char* n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(n[m % 12]) + std::to_string(m / 12 - 1);
}

static void usage() {
    std::fprintf(stderr,
        "usage: genseq-render scene.json [--minutes M | --bars N] [-o out.mid] [--log events.txt]\n"
        "                     [--seed S] [--state state.json] [--window 1/96] [--ppq 960]\n"
        "                     [--performance commands.json]\n");
}

int main(int argc, char** argv) {
    if (argc < 2) { usage(); return 2; }
    std::string scenePath = argv[1], midOut, logOut, stateOut, perfPath;
    double minutes = 2.0; int bars = 0; uint64_t seedOverride = 0; bool haveSeed = false;
    MusicalTime window = noteValue(1, 96);
    int ppq = 960;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { if (i + 1 >= argc) { usage(); std::exit(2); } return argv[++i]; };
        if (a == "--minutes") minutes = std::atof(next());
        else if (a == "--bars") bars = std::atoi(next());
        else if (a == "-o") midOut = next();
        else if (a == "--log") logOut = next();
        else if (a == "--seed") { seedOverride = std::strtoull(next(), nullptr, 0); haveSeed = true; }
        else if (a == "--state") stateOut = next();
        else if (a == "--ppq") ppq = std::atoi(next());
        else if (a == "--performance") perfPath = next();
        else if (a == "--window") { if (!parseDuration(next(), window)) { std::fprintf(stderr, "bad --window\n"); return 2; } }
        else { usage(); return 2; }
    }

    SceneConfig scene; std::string err;
    if (!loadSceneFile(scenePath, scene, nullptr, &err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 1; }
    if (haveSeed) scene.seed = seedOverride;
    Engine engine;
    if (!engine.prepare(scene, &err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 1; }

    std::vector<TimedCommand> perf;
    if (!perfPath.empty()) {
        std::ifstream pf(perfPath);
        std::stringstream ss; ss << pf.rdbuf();
        Json pj;
        if (!pf || !Json::parse(ss.str(), pj, &err) || !parsePerformance(pj, engine, perf, &err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 1; }
    }
    std::size_t nextCmd = 0;
    TempoMap tempo(scene.bpm);
    MusicalTime end = bars > 0 ? engine.barLength() * bars : tempo.musicalAt(minutes * 60.0);
    std::vector<OutEvent> all;
    static OutBuffer buf;
    // Output tracks by voice id, so a transition's voices keep their tracks.
    struct Track { std::string id, name, engine; };
    std::vector<Track> tracks;
    auto trackOf = [&](int v) -> int8_t {
        const VoiceConfig* c = engine.eventVoice(v);
        if (!c) return -1;
        for (std::size_t k = 0; k < tracks.size(); ++k) if (tracks[k].id == c->id) return static_cast<int8_t>(k);
        tracks.push_back({c->id, c->name, toString(c->engine)});
        return static_cast<int8_t>(tracks.size() - 1);
    };
    for (int i = 0; i < engine.voiceCount(); ++i) trackOf(i);
    auto take = [&] { for (auto e : buf) { e.voice = trackOf(e.voice); all.push_back(e); } };
    const std::string perfDir = perfPath.find('/') == std::string::npos ? std::string() : perfPath.substr(0, perfPath.rfind('/') + 1);
    for (MusicalTime t = 0; t < end;) {
        MusicalTime t1 = std::min(end, t + window);
        if (nextCmd < perf.size()) t1 = std::min(t1, std::max(t, perf[nextCmd].at));
        if ((engine.transitionPhase() == 1 || engine.transitionPhase() == 2) && engine.transitionSwitch() > t)
            t1 = std::min(t1, engine.transitionSwitch());     // events before the switch are labelled by the scene before it
        buf.clear();
        while (nextCmd < perf.size() && perf[nextCmd].at <= t) {
            const TimedCommand& c = perf[nextCmd++];
            if (c.input) { engine.input().push(c.ev); continue; }
            if (!c.scenePath.empty()) {                       // a transition: load and build the target now
                SceneConfig target;
                std::ifstream probe(c.scenePath);
                const std::string path = probe || perfDir.empty() || c.scenePath[0] == '/' ? c.scenePath : perfDir + c.scenePath;
                if (!loadSceneFile(path, target, nullptr, &err) || !engine.prepareTransition(target, c.tx, &err)) {
                    std::fprintf(stderr, "error: transition to %s: %s\n", path.c_str(), err.c_str()); return 1;
                }
            }
            engine.apply(c.cmd, buf);
        }
        if (t1 == t) { take(); continue; }
        t = t1;
        engine.render(t, buf);
        take();
    }
    if (!stateOut.empty()) {
        std::ofstream f(stateOut);
        f << saveRuntimeState(engine).dump(1) << "\n";
    }
    buf.clear();
    engine.stop(buf);
    take();
    // Humanised timing can be early: the engine delays everything by a fixed latency, which a file does not need.
    if (const MusicalTime lat = engine.outputLatency(); lat > 0)
        for (auto& e : all) e.time = std::max<MusicalTime>(0, e.time - lat);

    std::vector<std::string> names;
    for (const auto& tr : tracks) names.push_back(tr.name);
    if (!midOut.empty()) {
        auto bytes = writeSmfByVoice(all, names, tempo, ppq, scene.beatsPerBar, scene.beatUnit);
        std::ofstream f(midOut, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    uint64_t h = 1469598103934665603ull;
    auto mixIn = [&](uint64_t x) { for (int k = 0; k < 8; ++k) { h ^= (x >> (8 * k)) & 0xFF; h *= 1099511628211ull; } };
    for (const auto& e : all) { mixIn(static_cast<uint64_t>(e.time)); mixIn(e.port); mixIn(e.status); mixIn(e.d1); mixIn(e.d2); }
    if (!logOut.empty()) {
        std::ofstream f(logOut);
        MusicalTime bar = engine.barLength();
        for (const auto& e : all) {
            int64_t barNo = e.time / bar + 1;
            double beat = static_cast<double>(e.time % bar) / static_cast<double>(kQuarter) + 1.0;
            const int kind = e.status & 0xF0;
            const bool note = kind == 0x80 || kind == 0x90;
            char what[16];
            if (note) std::snprintf(what, sizeof what, "%s", noteName(e.d1).c_str());
            else if (kind == 0xE0) std::snprintf(what, sizeof what, "%d", (e.d2 << 7) | e.d1);
            else std::snprintf(what, sizeof what, "%d", e.d1);
            char line[160];
            std::snprintf(line, sizeof line, "%5" PRId64 ":%-7.3f %-14s ch%-2d %-4s %-5s %3d\n", barNo, beat,
                          e.voice >= 0 ? names[static_cast<std::size_t>(e.voice)].c_str() : "-", (e.status & 0x0F) + 1,
                          kind == 0x90 ? "on" : kind == 0x80 ? "off" : kind == 0xB0 ? "cc" : kind == 0xE0 ? "bend" : kind == 0xD0 ? "pres" : "?",
                          what, kind == 0xE0 ? 0 : e.d2);
            f << line;
        }
    }
    // Summary
    std::printf("%s — %s, %.0f BPM, seed %" PRIu64 ", %.2f min\n", scene.name.c_str(), scenePath.c_str(), scene.bpm, scene.seed,
                tempo.secondsAt(end) / 60.0);
    for (int i = 0; i < static_cast<int>(tracks.size()); ++i) {
        int n = 0, lo = 128, hi = -1;
        std::map<int, int> hist;
        for (const auto& e : all) if (e.voice == i && (e.status & 0xF0) == 0x90) { ++n; lo = std::min<int>(lo, e.d1); hi = std::max<int>(hi, e.d1); ++hist[e.d1]; }
        std::printf("  %-14s %-20s notes %5d", names[static_cast<std::size_t>(i)].c_str(), tracks[static_cast<std::size_t>(i)].engine.c_str(), n);
        if (n) std::printf("  range %s–%s  distinct %zu", noteName(lo).c_str(), noteName(hi).c_str(), hist.size());
        std::printf("\n");
    }
    for (int i = 0; i < engine.voiceCount(); ++i) {            // ornaments by function (docs/SATIE.md)
        const auto& oc = engine.voice(i).ornCount;
        uint32_t total = 0; for (auto x : oc) total += x;
        if (!total) continue;
        std::printf("  ornaments %-14s", engine.voice(i).cfg.name.c_str());
        for (int k = 1; k < static_cast<int>(OrnKind::Count); ++k) if (oc[static_cast<std::size_t>(k)]) std::printf(" %s %u", toString(static_cast<OrnKind>(k)), oc[static_cast<std::size_t>(k)]);
        if (engine.voice(i).ornUnresolved) std::printf("  (unresolved %u)", engine.voice(i).ornUnresolved);
        std::printf("\n");
    }
    std::printf("  events %zu, hash %016" PRIx64 ", sounding after stop: %d\n", all.size(), h, engine.ownership().soundingCount());
    return 0;
}
