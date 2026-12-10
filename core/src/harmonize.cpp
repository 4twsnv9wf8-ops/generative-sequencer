// genseq — harmonizing a fixed melody (see harmonize.hpp).
#include "genseq/harmonize.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include "genseq/random.hpp"

namespace genseq {
namespace {

int fm(int a, int n) { const int r = a % n; return r < 0 ? r + n : r; }
int semis(const int8_t* offs, int n, int d) {
    const int q = d >= 0 ? d / n : -((-d + n - 1) / n);
    return offs[fm(d, n)] + 12 * q;
}
uint8_t qualityOf(const int8_t* offs, int n, int r) {
    const int t = semis(offs, n, r + 2) - semis(offs, n, r), f = semis(offs, n, r + 4) - semis(offs, n, r);
    if (t == 4 && f == 7) return 0;
    if (t == 3 && f == 7) return 1;
    if (t == 3 && f == 6) return 2;
    if (t == 4 && f == 8) return 3;
    return 4;
}
int strengthAt(int at, int bar) {
    if (bar > 0 && at % bar == 0) return 3;
    if (at % kPhraseTPQ == 0) return 2;
    if (at % (kPhraseTPQ / 2) == 0) return 1;
    return 0;
}

float transition(HarmonyStyle st, int n, int p, int r, const int8_t* offs) {
    const int i = fm(r - p, n);
    if (n != 7) return i == 0 ? -0.3f : (i == 1 || i == n - 1) ? 0.8f : 0.3f;
    switch (st) {
        case HarmonyStyle::Plain:
            return i == 3 ? 1.6f : i == 4 ? 0.8f : i == 1 ? 1.0f : i == 6 ? 0.3f : i == 5 ? 0.8f : i == 2 ? 0.2f : -0.6f;
        case HarmonyStyle::Modal: {
            float v = (i == 1 || i == 6) ? 1.4f : i == 3 ? 0.6f : i == 4 ? 0.5f : i == 0 ? -0.4f : 0.1f;
            if (p == 4 && r == 0 && qualityOf(offs, n, 4) == 0 && qualityOf(offs, n, 0) == 1) v -= 1.0f;   // no borrowed dominant pull
            return v;
        }
        case HarmonyStyle::Rich:
            return i == 3 ? 1.6f : i == 4 ? 0.8f : i == 1 ? 1.0f : i == 6 ? 0.4f : i == 5 ? 1.0f : i == 2 ? 0.5f : -1.2f;
        case HarmonyStyle::Pedal:
        case HarmonyStyle::Count:
            return (i == 1 || i == 6) ? 1.0f : i == 0 ? -0.2f : 0.4f;
    }
    return 0;
}

// The value of class `t` (mod n) in [lo, hi] nearest `near`; INT32_MIN if none.
int nearestIn(int t, int n, int lo, int hi, int near) {
    int best = INT32_MIN;
    for (int v = lo; v <= hi; ++v)
        if (fm(v - t, n) == 0 && (best == INT32_MIN || std::abs(v - near) < std::abs(best - near))) best = v;
    return best;
}

void addNote(Phrase& p, int degree, int at, int len, int vel, int gate, bool merge) {
    if (len <= 0) return;
    if (merge && !p.notes.empty()) {
        PhraseNote& last = p.notes[p.notes.size() - 1];
        if (last.degree == degree && last.at + last.len == at) { last.len += len; return; }
    }
    if (p.notes.size() >= kPhraseNotes) return;
    PhraseNote x;
    x.degree = static_cast<int16_t>(degree); x.at = at; x.len = len;
    x.vel = static_cast<uint8_t>(vel); x.gate = static_cast<uint16_t>(gate);
    p.notes.push_back(x);
}

} // namespace

bool harmonize(const Phrase& melody, const int8_t* offs, int n, HarmonyStyle style, HarmonyTexture texture, int slotLen,
               uint32_t seed, Harmonization& out, bool veiled) {
    out = Harmonization{};
    if (melody.notes.empty() || melody.length <= 0 || n < 5 || n > 12 || !offs) return false;
    const int L = melody.length;
    slotLen = std::max(kPhraseTPQ, slotLen);
    while ((L + slotLen - 1) / slotLen > kHarmonySlots) slotLen *= 2;
    const int S = (L + slotLen - 1) / slotLen;
    out.slots = S; out.slotLen = slotLen;

    // how well each chord holds the melody in each slot
    std::array<std::array<float, 12>, kHarmonySlots> fit{};
    std::array<int, kHarmonySlots> low{};
    low.fill(INT32_MAX);
    for (const PhraseNote& x : melody.notes) {
        for (int s = 0; s < S; ++s) {
            const int a = std::max(x.at, s * slotLen), b = std::min(x.at + x.len, std::min(L, (s + 1) * slotLen));
            if (b <= a) continue;
            const bool strong = x.at < s * slotLen || strengthAt(x.at, melody.bar) >= 2;
            const float w = static_cast<float>(b - a) / static_cast<float>(kPhraseTPQ) * (strong ? 1.5f : 1.0f);
            low[static_cast<std::size_t>(s)] = std::min(low[static_cast<std::size_t>(s)], static_cast<int>(x.degree));
            for (int r = 0; r < n; ++r) {
                const int d = fm(x.degree - r, n);
                const float tone = (d == 0 || d == 2 || d == 4) ? 1.0f : (style == HarmonyStyle::Rich && d == 6) ? 0.8f : 0.0f;
                fit[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)] += tone > 0 ? w * tone : w * (strong ? -0.9f : -0.35f);
            }
        }
    }
    Rng rng(seed, 0x4A12);
    for (int s = 0; s < S; ++s)
        for (int r = 0; r < n; ++r) {
            float& f = fit[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)];
            const uint8_t q = qualityOf(offs, n, r);
            if (q >= 2) f -= style == HarmonyStyle::Rich ? 0.4f : 1.1f;
            if (seed) f += (static_cast<float>(rng.below(1000)) / 1000.0f - 0.5f) * 1.8f;
            if (veiled) {                                                  // no arrival confirmed at either end
                if ((s == 0 || s == S - 1) && r == 0) f -= 3.5f;
                continue;
            }
            if (s == 0 && r == 0) f += 2.0f;
            if (s == S - 1 && r == 0) f += 3.0f;
            if (s == S - 1 && r == 4 && style == HarmonyStyle::Plain) f += 0.8f;
        }

    // the best path through the slots
    std::array<std::array<float, 12>, kHarmonySlots> best{};
    std::array<std::array<int8_t, 12>, kHarmonySlots> from{};
    for (int r = 0; r < n; ++r) best[0][static_cast<std::size_t>(r)] = fit[0][static_cast<std::size_t>(r)];
    for (int s = 1; s < S; ++s)
        for (int r = 0; r < n; ++r) {
            float m = -1e9f; int arg = 0;
            for (int p = 0; p < n; ++p) {
                const float v = best[static_cast<std::size_t>(s - 1)][static_cast<std::size_t>(p)] + transition(style, n, p, r, offs);
                if (v > m) { m = v; arg = p; }
            }
            best[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)] = m + fit[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)];
            from[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)] = static_cast<int8_t>(arg);
        }
    int r = 0;
    for (int k = 1; k < n; ++k) if (best[static_cast<std::size_t>(S - 1)][static_cast<std::size_t>(k)] > best[static_cast<std::size_t>(S - 1)][static_cast<std::size_t>(r)]) r = k;
    for (int s = S - 1; s >= 0; --s) {
        out.root[static_cast<std::size_t>(s)] = static_cast<int8_t>(r);
        out.quality[static_cast<std::size_t>(s)] = qualityOf(offs, n, r);
        out.seventh[static_cast<std::size_t>(s)] = style == HarmonyStyle::Rich && !(s == S - 1 && r == 0) ? 1 : 0;
        if (s > 0) r = from[static_cast<std::size_t>(s)][static_cast<std::size_t>(r)];
    }

    // voiced below the melody with the smallest motion
    for (Phrase* p : {&out.upper, &out.middle, &out.bass}) {
        *p = Phrase{};
        p->length = L; p->bar = melody.bar; p->unit = melody.unit; p->character = melody.character; p->kind = PhraseKind::Motif;
    }
    out.bass.kind = PhraseKind::Bass;
    int prevB = -2 * n + 2, prevA = 0, prevT = 0, lastLow = 0;
    bool first = true;
    for (int s = 0; s < S; ++s) {
        const auto us = static_cast<std::size_t>(s);
        const int rt = out.root[us];
        int lo = low[us] == INT32_MAX ? lastLow : low[us];
        lastLow = lo;
        if (first) { prevA = lo - 2; prevT = lo - 5; }
        const int bassDeg = style == HarmonyStyle::Pedal ? -2 * n : nearestIn(rt, n, -2 * n - 3, -n - 1, prevB);
        int t1 = veiled ? rt + 1 : rt + 2, t2 = out.seventh[us] ? rt + 6 : rt + 4;   // veiled: the second for the third
        if (style == HarmonyStyle::Pedal && rt != 0) {                     // over the pedal, the chord's other tones
            if (fm(t1, n) == 0) t1 = rt;
            if (fm(t2, n) == 0) t2 = rt;
        }
        int alto = 0, tenor = 0, cost = INT32_MAX;
        for (int k = 0; k < 2; ++k) {
            const int ta = k ? t2 : t1, tb = k ? t1 : t2;
            int a = nearestIn(ta, n, lo - n, lo - 1, prevA);
            if (a == INT32_MIN) continue;
            int b = nearestIn(tb, n, bassDeg + 1, a - 1, prevT);
            if (b == INT32_MIN) b = nearestIn(tb, n, a - n, a - 1, prevT);
            if (b == INT32_MIN) continue;
            const int c = std::abs(a - prevA) + std::abs(b - prevT);
            if (c < cost) { cost = c; alto = a; tenor = b; }
        }
        if (cost == INT32_MAX) { alto = lo - 2; tenor = lo - 4; }
        prevA = alto; prevT = tenor; prevB = bassDeg; first = false;

        const int at = s * slotLen, len = std::min(slotLen, L - at);
        if (texture == HarmonyTexture::Held) {
            addNote(out.upper, alto, at, len, 58, 960, true);
            addNote(out.middle, tenor, at, len, 56, 960, true);
            addNote(out.bass, bassDeg, at, len, 68, 960, true);
        } else {
            for (int t = at; t < at + len; t += kPhraseTPQ / 2) {
                const int l = std::min(kPhraseTPQ / 2, at + len - t), v = t % kPhraseTPQ == 0 ? 62 : 50;
                addNote(out.upper, alto, t, l, v, 550, false);
                addNote(out.middle, tenor, t, l, v - 2, 550, false);
            }
            for (int t = at; t < at + len; t += kPhraseTPQ) addNote(out.bass, bassDeg, t, std::min(kPhraseTPQ, at + len - t), 64, 700, false);
        }
    }
    return true;
}

} // namespace genseq
