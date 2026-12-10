// genseq — MIDI events, note ownership, pending-event queue, CC throttling and
// Standard MIDI File output (ARCHITECTURE §12, §14.5).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "genseq/time.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kMaxPortsMidi = 8;

struct OutEvent {
    MusicalTime time = 0;
    uint8_t port = 0, status = 0, d1 = 0, d2 = 0;
    int8_t voice = -1;
    bool operator==(const OutEvent&) const = default;
};
using OutBuffer = FixedVector<OutEvent, 8192>;

enum class OverlapPolicy : uint8_t { Retrigger, Merge, Steal };
const char* toString(OverlapPolicy p);
bool parseOverlapPolicy(std::string_view s, OverlapPolicy& out);

// Scheduled note-on/off awaiting transmission, ordered by (time, kind, topo, seq).
struct PendingEvent {
    MusicalTime time = 0;
    uint8_t kind = 0;          // 0 = note-off, 1 = controller (sent before a note-on at the same time), 2 = note-on
    uint8_t topo = 0;
    uint32_t seq = 0;
    uint32_t token = 0;        // note instance identity
    uint8_t port = 0, channel = 0, note = 0, velocity = 0;   // a controller: note = data 1, velocity = data 2
    uint8_t status = 0;        // a controller: 0xB0, 0xD0 or 0xE0 (the channel is added)
    int8_t voice = -1;
    bool before(const PendingEvent& o) const {
        if (time != o.time) return time < o.time;
        if (kind != o.kind) return kind < o.kind;
        if (topo != o.topo) return topo < o.topo;
        return seq < o.seq;
    }
};

class PendingQueue {     // binary min-heap with fixed capacity
public:
    static constexpr std::size_t kCap = 8192;
    bool push(const PendingEvent& e);
    bool empty() const { return size_ == 0; }
    const PendingEvent& top() const { return heap_[0]; }
    PendingEvent pop();
    std::size_t size() const { return size_; }
    const PendingEvent& at(std::size_t i) const { return heap_[i]; }
    // Remove all entries for which pred(e) is true; keeps heap property.
    template <typename F> void removeIf(F pred) {
        std::size_t w = 0;
        for (std::size_t i = 0; i < size_; ++i) if (!pred(heap_[i])) heap_[w++] = heap_[i];
        size_ = w;
        for (std::size_t i = size_ / 2; i-- > 0;) down(i);
    }
    void clear() { size_ = 0; }
    // Change entries in place without changing their order keys (time, kind, topo, seq).
    template <typename F> void forEach(F f) { for (std::size_t i = 0; i < size_; ++i) f(heap_[i]); }

private:
    void up(std::size_t i);
    void down(std::size_t i);
    std::array<PendingEvent, kCap> heap_{};
    std::size_t size_ = 0;
};

// Explicit ownership of sounding notes per (port, channel, note) (§12.2).
class NoteOwnership {
public:
    // voice: whose note-on was sent; its note-off goes out labelled the same, whoever ends it (Stop included).
    struct Entry { uint16_t count = 0; int8_t voice = -1; uint32_t token = 0; };
    template <typename F> void forEachEntry(F f) { for (auto& e : table_) if (e.count) f(e); }
    std::array<OverlapPolicy, kMaxPortsMidi> policy{};
    // Processes a pending event; appends resulting MIDI to `out`.
    void process(const PendingEvent& e, OutBuffer& out);
    // Force-release one note instance now (used for held notes and voice flushes).
    void releaseNow(uint8_t port, uint8_t ch, uint8_t note, uint32_t token, MusicalTime t, int8_t voice, OutBuffer& out);
    // Release every sounding note (stop / panic).
    void releaseAll(MusicalTime t, OutBuffer& out);
    int soundingCount() const;
    Entry& entry(int port, int ch, int note) { return table_[static_cast<std::size_t>((port * 16 + ch) * 128 + note)]; }
    const Entry& entry(int port, int ch, int note) const { return table_[static_cast<std::size_t>((port * 16 + ch) * 128 + note)]; }

private:
    std::array<Entry, kMaxPortsMidi * 16 * 128> table_{};
};

// Controller throttling (§12.5): change detection, minimum interval, byte budget.
class CcThrottle {
public:
    struct PortConfig { double bytesPerSecond = 3125.0 * 0.5; double minIntervalSec = 0.010; };
    std::array<PortConfig, kMaxPortsMidi> config{};
    // Returns true if the CC should be sent now. Value is 0..127 (or 0..16383 if hiRes).
    bool allow(int port, int ch, int cc, int value, double nowSec, bool hiRes = false);

private:
    struct Slot { int16_t last = -1; double lastTime = -1e9; };
    std::array<Slot, kMaxPortsMidi * 16 * 128> slots_{};
    std::array<double, kMaxPortsMidi> budget_{};
    std::array<double, kMaxPortsMidi> budgetTime_{};
};

// Standard MIDI File (type 1) writer. Default 960 PPQ for compatibility; 6720 is
// exact for every engine grid (including septuplets) and is legal in SMF.
struct SmfTrack { std::string name; std::vector<OutEvent> events; };
// beatsPerBar > 0 writes a time signature (n/4, or n/8 with beatUnit 8) at the start.
std::vector<uint8_t> writeSmf(const std::vector<SmfTrack>& tracks, const TempoMap& tempo, int ppq = 960, int beatsPerBar = 0, int beatUnit = 4);
// Convenience: one track per voice index (and port/channel preserved).
std::vector<uint8_t> writeSmfByVoice(const std::vector<OutEvent>& events, const std::vector<std::string>& voiceNames,
                                     const TempoMap& tempo, int ppq = 960, int beatsPerBar = 0, int beatUnit = 4);

// Reading a Standard MIDI File (format 0 or 1) for learning material (not real-time).
struct SmfNote { int64_t on = 0, len = 0; uint8_t pitch = 0, vel = 0, channel = 0; int16_t track = 0; };
struct SmfData { int ppq = 480; std::vector<SmfNote> notes; int tracks = 0; };
bool readSmf(const std::vector<uint8_t>& bytes, SmfData& out, std::string* error);
// The top line of a file's notes: at each onset the highest note (onsets within ppq/16 count as one),
// as (pitch, ticks) pairs with rests (pitch −1) between notes; a silence longer than `breakTicks` ends a phrase.
// `track` −1 takes every track; `channel` −1 every channel (else 1–16).
std::vector<std::vector<std::pair<int, int64_t>>> smfTopLine(const SmfData& d, int track, int channel, int64_t breakTicks);

} // namespace genseq
