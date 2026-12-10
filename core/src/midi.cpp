#include <string>
#include <array>
#include "genseq/midi.hpp"
#include <algorithm>
#include <cmath>

namespace genseq {

const char* toString(OverlapPolicy p) {
    switch (p) {
        case OverlapPolicy::Retrigger: return "retrigger";
        case OverlapPolicy::Merge: return "merge";
        case OverlapPolicy::Steal: return "steal";
    }
    return "retrigger";
}
bool parseOverlapPolicy(std::string_view s, OverlapPolicy& out) {
    for (auto p : {OverlapPolicy::Retrigger, OverlapPolicy::Merge, OverlapPolicy::Steal})
        if (s == toString(p)) { out = p; return true; }
    return false;
}

// ---------------------------------------------------------------------------
bool PendingQueue::push(const PendingEvent& e) {
    if (size_ >= kCap) return false;
    heap_[size_] = e;
    up(size_++);
    return true;
}
PendingEvent PendingQueue::pop() {
    PendingEvent t = heap_[0];
    heap_[0] = heap_[--size_];
    if (size_) down(0);
    return t;
}
void PendingQueue::up(std::size_t i) {
    while (i > 0) {
        std::size_t p = (i - 1) / 2;
        if (!heap_[i].before(heap_[p])) break;
        std::swap(heap_[i], heap_[p]);
        i = p;
    }
}
void PendingQueue::down(std::size_t i) {
    for (;;) {
        std::size_t l = 2 * i + 1, r = l + 1, m = i;
        if (l < size_ && heap_[l].before(heap_[m])) m = l;
        if (r < size_ && heap_[r].before(heap_[m])) m = r;
        if (m == i) return;
        std::swap(heap_[i], heap_[m]);
        i = m;
    }
}

// ---------------------------------------------------------------------------
static void emit(OutBuffer& out, MusicalTime t, uint8_t port, uint8_t status, uint8_t d1, uint8_t d2, int8_t voice) {
    out.push_back({t, port, status, d1, d2, voice});
}

void NoteOwnership::process(const PendingEvent& e, OutBuffer& out) {
    if (e.kind == 1) { emit(out, e.time, e.port, static_cast<uint8_t>(e.status | e.channel), e.note, e.velocity, e.voice); return; }
    Entry& en = entry(e.port, e.channel, e.note);
    OverlapPolicy pol = policy[e.port];
    const uint8_t on = static_cast<uint8_t>(0x90 | e.channel), off = static_cast<uint8_t>(0x80 | e.channel);
    if (e.kind == 2) {   // note-on
        if (en.count == 0) {
            emit(out, e.time, e.port, on, e.note, e.velocity, e.voice);
            en.count = 1; en.token = e.token; en.voice = e.voice;
            return;
        }
        switch (pol) {
            case OverlapPolicy::Retrigger:
                emit(out, e.time, e.port, off, e.note, 0, en.voice);
                emit(out, e.time, e.port, on, e.note, e.velocity, e.voice);
                ++en.count; en.token = e.token; en.voice = e.voice;
                break;
            case OverlapPolicy::Merge:
                ++en.count;
                break;
            case OverlapPolicy::Steal:
                en.count = 1; en.token = e.token;   // previous owner's note-off becomes void
                break;
        }
        return;
    }
    // note-off
    if (en.count == 0) return;                      // already released (flush / steal)
    if (pol == OverlapPolicy::Steal) {
        if (e.token != en.token) return;
        en.count = 0;
        emit(out, e.time, e.port, off, e.note, 0, en.voice);
        return;
    }
    if (--en.count == 0) emit(out, e.time, e.port, off, e.note, 0, en.voice);
}

void NoteOwnership::releaseNow(uint8_t port, uint8_t ch, uint8_t note, uint32_t token, MusicalTime t, int8_t voice, OutBuffer& out) {
    PendingEvent e;
    e.time = t; e.kind = 0; e.token = token; e.port = port; e.channel = ch; e.note = note; e.voice = voice;
    process(e, out);
}

void NoteOwnership::releaseAll(MusicalTime t, OutBuffer& out) {
    for (int p = 0; p < kMaxPortsMidi; ++p)
        for (int c = 0; c < 16; ++c)
            for (int n = 0; n < 128; ++n) {
                Entry& en = entry(p, c, n);
                if (en.count) {
                    emit(out, t, static_cast<uint8_t>(p), static_cast<uint8_t>(0x80 | c), static_cast<uint8_t>(n), 0, en.voice);
                    en = {};
                }
            }
}

int NoteOwnership::soundingCount() const {
    int k = 0;
    for (const auto& e : table_) if (e.count) ++k;
    return k;
}

// ---------------------------------------------------------------------------
bool CcThrottle::allow(int port, int ch, int cc, int value, double now, bool hiRes) {
    Slot& s = slots_[static_cast<std::size_t>((port * 16 + ch) * 128 + cc)];
    if (s.last == value) return false;                                  // change detection
    if (now - s.lastTime < config[static_cast<std::size_t>(port)].minIntervalSec) return false;
    // token bucket: refill at bytesPerSecond, capacity = 1/10 s worth of bytes
    double cap = config[static_cast<std::size_t>(port)].bytesPerSecond * 0.1;
    double& b = budget_[static_cast<std::size_t>(port)];
    double& bt = budgetTime_[static_cast<std::size_t>(port)];
    if (bt == 0.0 && b == 0.0) b = cap;
    b = std::min(cap, b + (now - bt) * config[static_cast<std::size_t>(port)].bytesPerSecond);
    bt = now;
    double cost = hiRes ? 6.0 : 3.0;
    if (b < cost) return false;
    b -= cost;
    s.last = static_cast<int16_t>(value);
    s.lastTime = now;
    return true;
}

// ---------------------------------------------------------------------------
namespace {
void vlq(std::vector<uint8_t>& o, uint32_t v) {
    uint8_t buf[5]; int n = 0;
    buf[n++] = v & 0x7F;
    while (v >>= 7) buf[n++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
    while (n) o.push_back(buf[--n]);
}
void be32(std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s)); }
void be16(std::vector<uint8_t>& o, uint16_t v) { o.push_back(static_cast<uint8_t>(v >> 8)); o.push_back(static_cast<uint8_t>(v)); }
void chunk(std::vector<uint8_t>& o, const char* id, const std::vector<uint8_t>& body) {
    o.insert(o.end(), id, id + 4);
    be32(o, static_cast<uint32_t>(body.size()));
    o.insert(o.end(), body.begin(), body.end());
}
uint32_t toTicks(MusicalTime t, int ppq) {
    i128 num = static_cast<i128>(t) * ppq;
    return static_cast<uint32_t>(floorDiv(num + kQuarter / 2, kQuarter));   // round to nearest file tick
}
} // namespace

std::vector<uint8_t> writeSmf(const std::vector<SmfTrack>& tracks, const TempoMap& tempo, int ppq, int beatsPerBar, int beatUnit) {
    ppq = clampv(ppq, 24, 32767);
    std::vector<uint8_t> out;
    std::vector<uint8_t> hdr;
    be16(hdr, 1);
    be16(hdr, static_cast<uint16_t>(tracks.size() + 1));
    be16(hdr, static_cast<uint16_t>(ppq));
    chunk(out, "MThd", hdr);
    // Tempo track
    {
        std::vector<uint8_t> t;
        if (beatsPerBar > 0) {                                 // time signature n/4 or n/8
            vlq(t, 0); t.push_back(0xFF); t.push_back(0x58); t.push_back(4);
            t.push_back(static_cast<uint8_t>(clampv(beatsPerBar, 1, 255))); t.push_back(beatUnit == 8 ? 3 : 2); t.push_back(beatUnit == 8 ? 12 : 24); t.push_back(8);
        }
        uint32_t last = 0;
        for (const auto& s : tempo.segments()) {
            uint32_t tk = toTicks(s.start, ppq);
            vlq(t, tk - last); last = tk;
            uint32_t uspq = static_cast<uint32_t>(std::llround(60000000.0 / s.bpm));
            t.push_back(0xFF); t.push_back(0x51); t.push_back(3);
            t.push_back(static_cast<uint8_t>(uspq >> 16)); t.push_back(static_cast<uint8_t>(uspq >> 8)); t.push_back(static_cast<uint8_t>(uspq));
        }
        vlq(t, 0); t.push_back(0xFF); t.push_back(0x2F); t.push_back(0);
        chunk(out, "MTrk", t);
    }
    for (const auto& tr : tracks) {
        std::vector<uint8_t> t;
        vlq(t, 0); t.push_back(0xFF); t.push_back(0x03);
        vlq(t, static_cast<uint32_t>(tr.name.size()));
        t.insert(t.end(), tr.name.begin(), tr.name.end());
        uint32_t last = 0;
        for (const auto& e : tr.events) {
            uint32_t tk = toTicks(e.time, ppq);
            if (tk < last) tk = last;
            vlq(t, tk - last); last = tk;
            t.push_back(e.status); t.push_back(e.d1);
            if ((e.status & 0xE0) != 0xC0) t.push_back(e.d2);
        }
        vlq(t, 0); t.push_back(0xFF); t.push_back(0x2F); t.push_back(0);
        chunk(out, "MTrk", t);
    }
    return out;
}

std::vector<uint8_t> writeSmfByVoice(const std::vector<OutEvent>& events, const std::vector<std::string>& names, const TempoMap& tempo, int ppq, int beatsPerBar, int beatUnit) {
    std::vector<SmfTrack> tracks(names.size() + 1);
    for (std::size_t i = 0; i < names.size(); ++i) tracks[i].name = names[i];
    tracks.back().name = "system";
    for (const auto& e : events) {
        std::size_t k = (e.voice >= 0 && static_cast<std::size_t>(e.voice) < names.size()) ? static_cast<std::size_t>(e.voice) : names.size();
        tracks[k].events.push_back(e);
    }
    if (tracks.back().events.empty()) tracks.pop_back();
    return writeSmf(tracks, tempo, ppq, beatsPerBar, beatUnit);
}

// ---------------------------------------------------------------------------
// Standard MIDI File reader
bool readSmf(const std::vector<uint8_t>& b, SmfData& out, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = std::string("MIDI file: ") + m; return false; };
    std::size_t i = 0;
    auto u32 = [&](std::size_t at) { return (uint32_t(b[at]) << 24) | (uint32_t(b[at + 1]) << 16) | (uint32_t(b[at + 2]) << 8) | uint32_t(b[at + 3]); };
    auto u16 = [&](std::size_t at) { return static_cast<uint16_t>((b[at] << 8) | b[at + 1]); };
    if (b.size() < 14 || b[0] != 'M' || b[1] != 'T' || b[2] != 'h' || b[3] != 'd') return fail("not a Standard MIDI File");
    const uint32_t hl = u32(4);
    if (hl < 6 || 8 + hl > b.size()) return fail("bad header");
    const uint16_t ntr = u16(10), div = u16(12);
    if (div & 0x8000) return fail("SMPTE time is not supported; save the file with ticks per quarter note");
    out = SmfData{};
    out.ppq = div ? div : 480;
    i = 8 + hl;
    for (int t = 0; t < ntr && i + 8 <= b.size(); ++t) {
        if (!(b[i] == 'M' && b[i + 1] == 'T' && b[i + 2] == 'r' && b[i + 3] == 'k')) {   // skip an unknown chunk
            const uint32_t l = u32(i + 4); i += 8 + l; --t; continue;
        }
        const uint32_t len = u32(i + 4);
        std::size_t p = i + 8;
        const std::size_t end = std::min<std::size_t>(b.size(), p + len);
        int64_t tick = 0;
        uint8_t status = 0;
        std::array<std::array<int64_t, 128>, 16> onAt; for (auto& c : onAt) c.fill(-1);
        std::array<std::array<uint8_t, 128>, 16> velAt{};
        auto varlen = [&](uint32_t& v) { v = 0; for (int k = 0; k < 4 && p < end; ++k) { const uint8_t c = b[p++]; v = (v << 7) | (c & 0x7F); if (!(c & 0x80)) return true; } return false; };
        while (p < end) {
            uint32_t dt; if (!varlen(dt)) return fail("bad delta time");
            tick += dt;
            if (p >= end) break;
            uint8_t c = b[p];
            if (c & 0x80) { status = c; ++p; }
            else if (!status) return fail("running status without a status byte");
            if (status == 0xFF) {                                     // meta event
                if (p >= end) break;
                ++p; uint32_t l; if (!varlen(l)) return fail("bad meta length");
                p += l; status = 0; continue;
            }
            if (status == 0xF0 || status == 0xF7) { uint32_t l; if (!varlen(l)) return fail("bad sysex length"); p += l; status = 0; continue; }
            const uint8_t hi = status & 0xF0, ch = status & 0x0F;
            const int nData = (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
            if (p + static_cast<std::size_t>(nData) > end) break;
            const uint8_t d1 = b[p], d2 = nData == 2 ? b[p + 1] : 0;
            p += static_cast<std::size_t>(nData);
            const bool on = hi == 0x90 && d2 > 0, off = hi == 0x80 || (hi == 0x90 && d2 == 0);
            if (on || off) {
                auto& st = onAt[ch][d1 & 0x7F];
                if (st >= 0) { out.notes.push_back({st, std::max<int64_t>(1, tick - st), static_cast<uint8_t>(d1 & 0x7F), velAt[ch][d1 & 0x7F], static_cast<uint8_t>(ch + 1), static_cast<int16_t>(t)}); st = -1; }
                if (on) { st = tick; velAt[ch][d1 & 0x7F] = d2; }
            }
        }
        for (int ch = 0; ch < 16; ++ch) for (int n = 0; n < 128; ++n)   // notes never released: to the end of the track
            if (onAt[ch][n] >= 0) out.notes.push_back({onAt[ch][n], std::max<int64_t>(1, tick - onAt[ch][n]), static_cast<uint8_t>(n), velAt[ch][n], static_cast<uint8_t>(ch + 1), static_cast<int16_t>(t)});
        ++out.tracks;
        i = i + 8 + len;
    }
    std::stable_sort(out.notes.begin(), out.notes.end(), [](const SmfNote& a, const SmfNote& c) { return a.on < c.on; });
    return true;
}

std::vector<std::vector<std::pair<int, int64_t>>> smfTopLine(const SmfData& d, int track, int channel, int64_t breakTicks) {
    std::vector<SmfNote> top;
    const int64_t same = std::max(1, d.ppq / 16);
    for (const auto& n : d.notes) {
        if (track >= 0 && n.track != track) continue;
        if (channel >= 1 && n.channel != channel) continue;
        if (!top.empty() && n.on - top.back().on < same) { if (n.pitch > top.back().pitch) { top.back().pitch = n.pitch; top.back().len = n.len; } continue; }
        top.push_back(n);
    }
    std::vector<std::vector<std::pair<int, int64_t>>> out;
    std::vector<std::pair<int, int64_t>> cur;
    for (std::size_t k = 0; k < top.size(); ++k) {
        const SmfNote& n = top[k];
        const int64_t ioi = k + 1 < top.size() ? top[k + 1].on - n.on : n.len;
        if (ioi > breakTicks + n.len) {                               // a long silence: the phrase ends here
            cur.emplace_back(n.pitch, n.len);
            out.push_back(std::move(cur)); cur.clear();
            continue;
        }
        const int64_t len = std::min(n.len, ioi);
        cur.emplace_back(n.pitch, len);
        if (ioi - len >= same * 2) cur.emplace_back(-1, ioi - len);
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

} // namespace genseq
