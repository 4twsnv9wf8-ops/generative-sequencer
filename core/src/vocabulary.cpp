#include "genseq/vocabulary.hpp"
#include <algorithm>
#include <cmath>
#include "genseq/pitch.hpp"

namespace genseq {

namespace {
int lengthBin(int len) {
    const int s = std::max(1, (len + kPhrase16 / 2) / kPhrase16);
    return s <= 1 ? 0 : s == 2 ? 1 : s == 3 ? 2 : s <= 5 ? 3 : s <= 7 ? 4 : 5;
}
template <std::size_t N> void normalize(std::array<float, N>& a) {
    float s = 0;
    for (float v : a) s += v;
    if (s > 0) for (float& v : a) v /= s;
}
template <std::size_t N> float l1(const std::array<float, N>& a, const std::array<float, N>& b) {
    float d = 0;
    for (std::size_t i = 0; i < N; ++i) d += std::fabs(a[i] - b[i]);
    return d;
}
// One phrase's own profile (shares within it).
PhraseProfile single(const Phrase& x) {
    PhraseProfile p;
    const int n = static_cast<int>(x.notes.size());
    if (n == 0) return p;
    p.phrases = 1;
    int lo = x.notes[0].degree, hi = lo;
    float sum = 0;
    int64_t sounding = 0;
    for (int i = 0; i < n; ++i) {
        const auto& a = x.notes[static_cast<std::size_t>(i)];
        lo = std::min<int>(lo, a.degree); hi = std::max<int>(hi, a.degree);
        sum += a.degree;
        p.lengths[static_cast<std::size_t>(lengthBin(a.len))] += 1;
        p.onsets[static_cast<std::size_t>(floorMod(a.at / kPhrase16, 4))] += 1;
        sounding += a.len;
        p.velocity += a.vel; p.gate += a.gate;
        if (i + 1 < n) {
            const int d = x.notes[static_cast<std::size_t>(i + 1)].degree - a.degree;
            p.intervals[static_cast<std::size_t>(std::clamp(d, -7, 7) + 7)] += 1;
            p.contour[static_cast<std::size_t>(d < 0 ? 0 : d == 0 ? 1 : 2)] += 1;
        }
    }
    const auto& last = x.notes[static_cast<std::size_t>(n - 1)];
    p.endings[static_cast<std::size_t>(floorMod(last.degree, 7))] = 1;
    p.endLong = last.len >= 4 * kPhrase16 ? 1.f : 0.f;
    p.centre = sum / static_cast<float>(n);
    p.range = static_cast<float>(hi - lo);
    const int bars = std::max(1, x.bars());
    p.density = static_cast<float>(n) / static_cast<float>(bars);
    if (bars > 1 && x.bar > 0) {                        // bars whose onsets and lengths an earlier bar had
        int same = 0;
        for (int b = 1; b < bars; ++b)
            for (int e = 0; e < b; ++e) {
                bool eq = true;
                int cb = 0, ce = 0;
                for (const auto& y : x.notes) { if (y.at / x.bar == b) ++cb; if (y.at / x.bar == e) ++ce; }
                if (cb != ce || cb == 0) continue;
                std::size_t ib = 0, ie = 0;
                for (int k = 0; k < cb && eq; ++k) {
                    while (x.notes[ib].at / x.bar != b) ++ib;
                    while (x.notes[ie].at / x.bar != e) ++ie;
                    eq = x.notes[ib].at - b * x.bar == x.notes[ie].at - e * x.bar && x.notes[ib].len == x.notes[ie].len;
                    ++ib; ++ie;
                }
                if (eq) { ++same; break; }
            }
        p.repeats = static_cast<float>(same) / static_cast<float>(bars - 1);
    }
    p.velocity /= static_cast<float>(n); p.gate /= static_cast<float>(n);
    p.silence = x.length > 0 ? std::clamp(1.f - static_cast<float>(sounding) / static_cast<float>(x.length), 0.f, 1.f) : 0.f;
    normalize(p.intervals); normalize(p.contour); normalize(p.lengths); normalize(p.onsets);
    return p;
}
}  // namespace

PhraseProfile phraseProfile(const Phrase* phrases, int n) {
    PhraseProfile p;
    for (int i = 0; i < n; ++i) {
        const PhraseProfile s = single(phrases[i]);
        if (s.phrases == 0) continue;
        ++p.phrases;
        for (std::size_t k = 0; k < p.intervals.size(); ++k) p.intervals[k] += s.intervals[k];
        for (std::size_t k = 0; k < p.contour.size(); ++k) p.contour[k] += s.contour[k];
        for (std::size_t k = 0; k < p.lengths.size(); ++k) p.lengths[k] += s.lengths[k];
        for (std::size_t k = 0; k < p.endings.size(); ++k) p.endings[k] += s.endings[k];
        for (std::size_t k = 0; k < p.onsets.size(); ++k) p.onsets[k] += s.onsets[k];
        p.silence += s.silence; p.velocity += s.velocity; p.gate += s.gate;
        p.endLong += s.endLong; p.centre += s.centre; p.range += s.range; p.density += s.density; p.repeats += s.repeats;
    }
    if (p.phrases == 0) return p;
    const float k = static_cast<float>(p.phrases);
    normalize(p.intervals); normalize(p.contour); normalize(p.lengths); normalize(p.endings); normalize(p.onsets);
    p.silence /= k; p.velocity /= k; p.gate /= k;
    p.endLong /= k; p.centre /= k; p.range /= k; p.density /= k; p.repeats /= k;
    return p;
}

float profileDistance(const PhraseProfile& p, const Phrase& x) {
    if (p.phrases == 0) return 0;
    const PhraseProfile s = single(x);
    if (s.phrases == 0) return 10;
    float d = 0;
    d += 1.5f * l1(p.intervals, s.intervals);           // each term about 0…2
    d += 1.0f * l1(p.contour, s.contour);
    d += 1.5f * l1(p.lengths, s.lengths);
    d += 1.0f * (1.f - p.endings[static_cast<std::size_t>(floorMod(x.notes[x.notes.size() - 1].degree, 7))]);
    d += 0.5f * std::fabs(p.endLong - s.endLong);
    d += 0.5f * std::min(2.f, std::fabs(p.centre - s.centre) / 3.f);
    d += 0.5f * std::min(2.f, std::fabs(p.range - s.range) / 3.f);
    d += 1.0f * std::min(2.f, std::fabs(p.density - s.density) / 2.f);
    d += 1.0f * l1(p.onsets, s.onsets);
    d += 3.0f * std::fabs(p.silence - s.silence);
    d += 0.5f * std::min(2.f, std::fabs(p.velocity - s.velocity) / 8.f);
    d += 0.5f * std::min(2.f, std::fabs(p.gate - s.gate) / 80.f);
    d += 0.5f * std::fabs(p.repeats - s.repeats);
    return d;
}

}  // namespace genseq
