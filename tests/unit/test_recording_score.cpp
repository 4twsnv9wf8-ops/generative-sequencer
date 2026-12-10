// A recorded performance written as a score (docs/ENSEMBLE.md §7).
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "genseq/notation.hpp"
#include "genseq/pitch.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
struct Smf {
    std::vector<uint8_t> f = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0, 0, 0x01, 0xE0};   // format 1, 480 to the quarter
    int tracks = 0;
    static void vlq(std::vector<uint8_t>& o, uint32_t v) {
        uint8_t t[5]; int k = 0;
        t[k++] = v & 0x7F;
        while (v >>= 7) t[k++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
        while (k) o.push_back(t[--k]);
    }
    void track(const std::vector<uint8_t>& body) {
        f.insert(f.end(), {'M', 'T', 'r', 'k'});
        const auto n = static_cast<uint32_t>(body.size() + 4);
        for (int s = 24; s >= 0; s -= 8) f.push_back(static_cast<uint8_t>(n >> s));
        f.insert(f.end(), body.begin(), body.end());
        f.insert(f.end(), {0x00, 0xFF, 0x2F, 0x00});
        f[11] = static_cast<uint8_t>(++tracks);
    }
};
std::vector<uint8_t> named(const std::string& s) {
    std::vector<uint8_t> b = {0x00, 0xFF, 0x03, static_cast<uint8_t>(s.size())};
    b.insert(b.end(), s.begin(), s.end());
    return b;
}
void note(std::vector<uint8_t>& b, uint32_t delta, int key, bool on) {
    Smf::vlq(b, delta);
    b.insert(b.end(), {static_cast<uint8_t>(on ? 0x90 : 0x80), static_cast<uint8_t>(key), static_cast<uint8_t>(on ? 90 : 0)});
}
int count(const std::string& s, const std::string& what) {
    int n = 0;
    for (std::size_t i = s.find(what); i != std::string::npos; i = s.find(what, i + 1)) ++n;
    return n;
}
}

TEST_CASE("recording score: a part a voice, the meter and tempo heard, one line each, read to a thirty-second") {
    Smf m;
    std::vector<uint8_t> c = named("Compose");                       // the conductor: 100 to the minute, 3/4
    c.insert(c.end(), {0x00, 0xFF, 0x51, 0x03, 0x09, 0x27, 0xC0, 0x00, 0xFF, 0x58, 0x04, 0x03, 0x02, 0x18, 0x08});
    m.track(c);
    std::vector<uint8_t> bass = named("Bass");
    note(bass, 0, 36, true); note(bass, 480, 36, false);            // C2 a quarter
    note(bass, 7, 40, true); note(bass, 236, 40, false);            // E2 an eighth, a little late: read on the beat
    m.track(bass);
    std::vector<uint8_t> keys = named("Keys");
    note(keys, 0, 60, true); note(keys, 0, 64, true);               // C4 and E4 together: E4, the higher, is written
    note(keys, 960, 60, false); note(keys, 0, 64, false);
    m.track(keys);

    const auto& lib = ScaleLibrary::builtin();
    int major = 0;
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).key == "major" || lib.at(i).key == "ionian") { major = i; break; }
    int parts = 0;
    const std::string x = recordingMusicXML(m.f.data(), m.f.size(), NotationKey{0, major}, 4, 4, &parts);
    CHECK_EQ(parts, 2);
    CHECK(x.find("<part-name>Bass</part-name>") != std::string::npos);
    CHECK(x.find("<part-name>Keys</part-name>") != std::string::npos);
    CHECK(x.find("<beats>3</beats>") != std::string::npos);
    CHECK(x.find("<per-minute>100</per-minute>") != std::string::npos);
    CHECK(x.find("<sign>F</sign>") != std::string::npos);             // the bass in the bass clef
    const std::size_t k = x.find("<part id=\"P2\">");
    CHECK(k != std::string::npos);
    const std::string keysPart = x.substr(k);
    CHECK_EQ(count(keysPart, "<step>E</step><octave>4</octave>"), 1);
    CHECK_EQ(count(keysPart, "<step>C</step><octave>4</octave>"), 0);
    const std::string bassPart = x.substr(0, k);
    CHECK_EQ(count(bassPart, "<step>E</step><octave>2</octave>"), 1);
    CHECK(bassPart.find("<type>eighth</type>") != std::string::npos);  // 236 ticks read as an eighth

    char buf[16];
    int n = 0;
    const int size = gs_score_recording_musicxml(m.f.data(), static_cast<int>(m.f.size()), 0, major, 4, 4, buf, 16, &n);
    CHECK_EQ(size, static_cast<int>(x.size()));
    CHECK_EQ(n, 2);
    CHECK(gs_score_recording_musicxml(m.f.data(), 10, 0, major, 4, 4, nullptr, 0, &n) == 0);
}
