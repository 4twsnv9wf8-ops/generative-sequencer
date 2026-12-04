// genseq — musical time, voice clocks and tempo map (ARCHITECTURE §3).
#pragma once
#include <cstdint>
#include <vector>
#include "genseq/util.hpp"

namespace genseq {

// 6720 = 2^6·3·5·7: exact for 1/128 notes, triplets, quintuplets, septuplets.
constexpr int64_t kPPQ = 6720;
constexpr int64_t kSubticks = 65536;
using MusicalTime = int64_t;                       // in sub-ticks
constexpr MusicalTime kTick = kSubticks;
constexpr MusicalTime kQuarter = kPPQ * kSubticks;
constexpr MusicalTime kNever = INT64_MAX;

// Note value n/d of a whole note, e.g. noteValue(1,16) = a sixteenth.
constexpr MusicalTime noteValue(int64_t num, int64_t den) { return kQuarter * 4 * num / den; }

// ---------------------------------------------------------------------------
// VoiceClock maps master time → voice time with an exact rational rate.
// Every mapping is computed from absolute master time, so no error accumulates.
struct VoiceClock {
    MusicalTime anchorMaster = 0;   // master time at last rate change
    MusicalTime anchorVoice = 0;    // voice time at last rate change (excluding shift)
    int64_t rateNum = 1, rateDen = 1;
    MusicalTime shift = 0;          // discrete phase displacement (voice time)

    MusicalTime voiceTime(MusicalTime t) const {
        return anchorVoice + floorDiv(static_cast<i128>(t - anchorMaster) * rateNum, rateDen) + shift;
    }
    // Smallest master time t with voiceTime(t) >= v.
    MusicalTime masterTimeOf(MusicalTime v) const {
        return anchorMaster + ceilDiv(static_cast<i128>(v - shift - anchorVoice) * rateDen, rateNum);
    }
    // Change rate at master time t without a jump in voice time.
    void setRate(MusicalTime t, int64_t num, int64_t den) {
        anchorVoice = voiceTime(t) - shift;
        anchorMaster = t;
        rateNum = num; rateDen = den;
    }
    bool operator==(const VoiceClock&) const = default;
};

// ---------------------------------------------------------------------------
// TempoMap: musical ↔ physical time. Floating point is used ONLY here, for
// transmission; it never influences musical decisions.
class TempoMap {
public:
    struct Segment { MusicalTime start; double bpm; };
    explicit TempoMap(double bpm = 120.0) { segs_.push_back({0, bpm}); }
    void setTempo(MusicalTime at, double bpm);       // replaces any later segments
    double bpmAt(MusicalTime t) const;
    double secondsAt(MusicalTime t) const;           // physical seconds since t=0
    MusicalTime musicalAt(double seconds) const;
    const std::vector<Segment>& segments() const { return segs_; }

private:
    std::vector<Segment> segs_;
};

} // namespace genseq
