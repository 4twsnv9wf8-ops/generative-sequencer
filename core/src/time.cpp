#include "genseq/time.hpp"
#include <cmath>

namespace genseq {

void TempoMap::setTempo(MusicalTime at, double bpm) {
    while (!segs_.empty() && segs_.back().start >= at && segs_.size() > 1) segs_.pop_back();
    if (segs_.size() == 1 && at <= 0) { segs_[0].bpm = bpm; return; }
    segs_.push_back({at, bpm});
}

double TempoMap::bpmAt(MusicalTime t) const {
    double b = segs_.front().bpm;
    for (const auto& s : segs_) { if (s.start <= t) b = s.bpm; else break; }
    return b;
}

static double quartersToSeconds(double q, double bpm) { return q * 60.0 / bpm; }

double TempoMap::secondsAt(MusicalTime t) const {
    double sec = 0.0;
    for (std::size_t i = 0; i < segs_.size(); ++i) {
        MusicalTime a = segs_[i].start;
        MusicalTime b = (i + 1 < segs_.size()) ? segs_[i + 1].start : kNever;
        if (t <= a) break;
        MusicalTime end = t < b ? t : b;
        sec += quartersToSeconds(static_cast<double>(end - a) / static_cast<double>(kQuarter), segs_[i].bpm);
        if (t < b) break;
    }
    return sec;
}

MusicalTime TempoMap::musicalAt(double seconds) const {
    double acc = 0.0;
    for (std::size_t i = 0; i < segs_.size(); ++i) {
        MusicalTime a = segs_[i].start;
        bool last = i + 1 == segs_.size();
        double segSec = last ? INFINITY
            : quartersToSeconds(static_cast<double>(segs_[i + 1].start - a) / kQuarter, segs_[i].bpm);
        if (seconds <= acc + segSec) {
            double q = (seconds - acc) * segs_[i].bpm / 60.0;
            return a + static_cast<MusicalTime>(std::llround(q * static_cast<double>(kQuarter)));
        }
        acc += segSec;
    }
    return segs_.back().start;
}

} // namespace genseq
