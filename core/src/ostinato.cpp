#include "genseq/ostinato.hpp"
#include <algorithm>
#include <memory>
#include <numeric>

namespace genseq {

namespace {
int clampi(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }
int64_t lcm64(int64_t a, int64_t b) { return a / std::gcd(a, b) * b; }
uint32_t mix(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }

int steps(const OstinatoSpec& s) { return clampi(s.steps, 2, 32); }
int orderLen(const OstinatoSpec& s) { return s.order.empty() ? std::max<int>(1, static_cast<int>(s.vocab.size())) : static_cast<int>(s.order.size()); }
int octLen(const OstinatoSpec& s) { return s.octaves.empty() ? 1 : static_cast<int>(s.octaves.size()); }
uint32_t drawnOf(const OstinatoSpec& s) { const int n = clampi(s.steps, 2, 32); return s.drawn & (n >= 32 ? 0xffffffffU : ((1U << n) - 1U)); }
int every(const OstinatoSpec& s) { return s.pedalEvery >= 2 ? std::min(s.pedalEvery, 8) : 0; }
// notes of the line (not the pedal) before the pitch cycle comes round
int lineCycle(const OstinatoSpec& s) {
    int64_t m = lcm64(orderLen(s), octLen(s));
    if (every(s)) m = lcm64(m, every(s) - 1);
    return static_cast<int>(m);
}
} // namespace

int ostinatoOnsets(const OstinatoSpec& s, uint8_t* on) {
    const int n = steps(s);
    const int k = clampi(s.pulses, 1, n);
    uint8_t e[32]{};
    const uint32_t mask = n >= 32 ? 0xffffffffU : ((1U << n) - 1U);
    const bool drawn = (s.drawn & mask) != 0;
    if (drawn) for (int i = 0; i < n; ++i) e[i] = (s.drawn >> i) & 1U;      // as drawn
    else for (int i = 0; i < n; ++i) e[i] = (i * k) % n < k ? 1 : 0;       // evenly spread, the first on the downbeat
    for (int i = 0; i < n; ++i) on[i] = e[((i - s.rotation) % n + n) % n];
    if (s.syncopation > 0) {                                                 // notes on a beat move just before it
        for (int i = 4; i < n; i += 4) {
            if (!on[i] || static_cast<int>(mix(static_cast<uint32_t>(i) * 2654435761U + static_cast<uint32_t>(n)) % 1000) >= s.syncopation) continue;
            const int before = i - 1, after = i + 1 < n ? i + 1 : -1;
            if (!on[before]) { on[i] = 0; on[before] = 1; }
            else if (after >= 0 && !on[after]) { on[i] = 0; on[after] = 1; }
        }
    }
    int count = 0;
    for (int i = 0; i < n; ++i) count += on[i];
    if (s.delaySteps > 0 && s.delayRepeats > 0 && !drawn) {                  // room for the echoes (a drawn rhythm stays)
        int kept[32], nk = 0;
        for (int t = 0; t < n; ++t) {
            if (!on[t]) continue;
            bool echoed = false;
            for (int j = 0; j < nk && !echoed; ++j)
                for (int r = 1; r <= s.delayRepeats; ++r) if (kept[j] + r * s.delaySteps == t) { echoed = true; break; }
            if (echoed && count > 2) { on[t] = 0; --count; }
            else kept[nk++] = t;
        }
    }
    return count;
}

int ostinatoPitchCycle(const OstinatoSpec& s) {
    const int line = lineCycle(s);
    return every(s) ? line / (every(s) - 1) * every(s) : line;
}

PitchRef ostinatoPitch(const OstinatoSpec& s, int n) {
    PitchRef r;
    const int k = every(s);
    if (k && n % k == k - 1) { r.degree = static_cast<int16_t>(s.pedal); r.octave = -1; return r; }
    const int j = k ? n / k * (k - 1) + n % k : n;                           // the note of the line
    const int idx = s.order.empty() ? j % orderLen(s) : s.order[static_cast<std::size_t>(j % orderLen(s))];
    r.degree = s.vocab.empty() ? 0 : s.vocab[static_cast<std::size_t>(clampi(idx, 0, static_cast<int>(s.vocab.size()) - 1))];
    r.octave = s.octaves.empty() ? 0 : s.octaves[static_cast<std::size_t>(j % octLen(s))];
    return r;
}

namespace {
int floorDivI(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
int modI(int a, int b) { return ((a % b) + b) % b; }
int diatonic(const PitchRef& r) { return r.degree + 7 * r.octave; }
bool clashes(int a, int b) { const int d = modI(a - b, 7); return d == 1 || d == 6; }   // a second or a seventh
} // namespace

int ostinatoLine(const OstinatoSpec& s, PitchRef* out, int cap) {
    const int pc = ostinatoPitchCycle(s);
    const int base = std::min(pc, cap);
    for (int i = 0; i < base; ++i) out[i] = ostinatoPitch(s, i);
    if (!s.avoidEchoes || s.delaySteps <= 0 || s.delayRepeats <= 0 || s.vocab.size() < 2) return base;
    const int n = steps(s);
    uint8_t on[32]{};
    const int k = ostinatoOnsets(s, on);
    if (k == 0) return base;
    const int64_t L64 = lcm64(pc, k);
    if (L64 > cap) return base;
    const int L = static_cast<int>(L64);
    int pos[32], span[32], nk = 0;
    for (int i = 0; i < n; ++i) if (on[i]) pos[nk++] = i;
    for (int i = 0; i < k; ++i) span[i] = (i + 1 < k ? pos[i + 1] : pos[0] + n) - pos[i];
    auto when = [&](int j) { return floorDivI(j, k) * n + pos[modI(j, k)]; };
    auto lasts = [&](int j) { return std::max(1, (span[modI(j, k)] * clampi(s.gate, 50, 1000) + 999) / 1000); };
    const int every = s.pedalEvery >= 2 ? std::min(s.pedalEvery, 8) : 0;
    const int reach = s.delayRepeats * s.delaySteps + 32;
    PitchRef chosen[kMaxSteps];
    for (int i = 0; i < L; ++i) chosen[i] = ostinatoPitch(s, i);
    for (int pass = 0; pass < 2; ++pass) {                                   // the second sees the notes before the first
        for (int i = 0; i < L; ++i) {
            if (every && i % every == every - 1) continue;                   // the pedal stays
            const int ti = when(i);
            int sounding[64], ns = 0;
            for (int j = i - 1; j > i - L && ns < 64; --j) {
                const int tj = when(j);
                if (ti - tj > reach) break;
                for (int r = 1; r <= s.delayRepeats; ++r) {
                    const int at = tj + r * s.delaySteps;
                    if (at <= ti && ti < at + lasts(j)) { sounding[ns++] = diatonic(chosen[modI(j, L)]); break; }
                }
            }
            const PitchRef want = ostinatoPitch(s, i);
            auto ok = [&](int d) { for (int q = 0; q < ns; ++q) if (clashes(d, sounding[q])) return false; return true; };
            if (ok(diatonic(want))) { chosen[i] = want; continue; }
            int best = -1, bestDist = 99;
            for (int8_t v : s.vocab) {
                PitchRef c = want; c.degree = v;
                const int dist = std::abs(v - want.degree);
                if (dist > 0 && dist < bestDist && ok(diatonic(c))) { best = v; bestDist = dist; }
            }
            chosen[i] = want;
            if (best >= 0) chosen[i].degree = static_cast<int16_t>(best);
        }
    }
    for (int i = 0; i < L; ++i) out[i] = chosen[i];
    return L;
}

void ostinatoPattern(const OstinatoSpec& s, Pattern& p) {
    p = Pattern{};
    const int n = steps(s);
    uint8_t on[32]{};
    ostinatoOnsets(s, on);
    p.rhythm.length = static_cast<uint16_t>(n);
    for (int i = 0; i < n; ++i) p.rhythm.at(i) = {on[i] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1, 1};
    PitchRef line[kMaxSteps];
    const int pc = ostinatoLine(s, line, kMaxSteps);
    p.pitch.length = static_cast<uint16_t>(pc);
    p.pitch.advance = AdvanceMode::PerTrigger;
    for (int i = 0; i < pc; ++i) { PitchStep st; st.notes.push_back(line[i]); p.pitch.at(i) = st; }
    p.velocity.advance = p.artic.advance = AdvanceMode::PerTrigger;
    const int a = s.accents.empty() ? 1 : static_cast<int>(s.accents.size());
    p.velocity.length = static_cast<uint16_t>(a);
    for (int i = 0; i < a; ++i) {
        const bool acc = !s.accents.empty() && s.accents[static_cast<std::size_t>(i)];
        p.velocity.at(i) = {static_cast<uint8_t>(clampi(acc ? s.velHigh : s.velLow, 1, 127)), acc};
    }
    p.artic.length = 1;
    p.artic.at(0).gatePermille = static_cast<uint16_t>(clampi(s.gate, 50, 1000));
    p.prob.length = 1; p.prob.at(0).threshold = kProbOne;
}

int64_t ostinatoPeriod(const OstinatoSpec& s) {
    uint8_t on[32]{};
    const int k = ostinatoOnsets(s, on);
    const int n = steps(s);
    if (k == 0) return n;
    PitchRef line[kMaxSteps];
    const int64_t notes = lcm64(ostinatoLine(s, line, kMaxSteps), s.accents.empty() ? 1 : static_cast<int64_t>(s.accents.size()));
    return notes / std::gcd(notes, static_cast<int64_t>(k)) * n;             // rhythm cycles until the notes come round
}

void ostinatoPhrase(const OstinatoSpec& s, int count, int barTicks, int scaleSize, Phrase& out) {
    out = Phrase{};
    out.kind = PhraseKind::Ostinato;
    out.bar = barTicks > 0 ? barTicks : 4 * kPhraseTPQ;
    const int n = steps(s);
    count = clampi(count, 1, kMaxSteps);
    uint8_t on[32]{};
    ostinatoOnsets(s, on);
    const int size = std::max(1, scaleSize);
    PitchRef line[kMaxSteps];
    const int L = std::max(1, ostinatoLine(s, line, kMaxSteps));
    int note = 0;
    for (int t = 0; t < count && out.notes.size() < static_cast<std::size_t>(kPhraseNotes); ++t) {
        if (!on[t % n]) continue;
        int next = t + 1;
        while (next < count && !on[next % n]) ++next;
        const PitchRef r = line[note % L];
        PhraseNote x;
        x.degree = static_cast<int16_t>(r.degree + size * r.octave);
        const bool acc = !s.accents.empty() && s.accents[static_cast<std::size_t>(note % static_cast<int>(s.accents.size()))];
        x.vel = static_cast<uint8_t>(clampi(acc ? s.velHigh : s.velLow, 1, 127));
        x.at = t * kPhrase16;
        x.len = (next - t) * kPhrase16;
        x.gate = static_cast<uint16_t>(clampi(s.gate, 50, 1000));
        out.notes.push_back(x);
        ++note;
    }
    out.length = count * kPhrase16;
}

OstinatoSpec ostinatoDevelop(const OstinatoSpec& in, uint32_t seed, int stage, const char** what) {
    OstinatoSpec s = in;
    if (what) *what = nullptr;
    static const int8_t wider[] = {0, 4, 2, 6, 1, 3, 5, 7};               // the order notes join the vocabulary
    auto before = std::make_unique<Pattern>(), after = std::make_unique<Pattern>();
    for (int k = 1; k <= stage; ++k) {
        uint32_t r = mix(seed * 0x9e3779b9U + static_cast<uint32_t>(k));
        ostinatoPattern(s, *before);
        const OstinatoSpec was = s;
        for (int tries = 0; tries < 24; ++tries, r = mix(r + 0x6d2b79f5U)) {
            const int kind = static_cast<int>(r % 9);
            const uint32_t x = mix(r ^ 0xa5a5a5a5U);
            const char* did = nullptr;
            switch (kind) {
                case 0: s.rotation = (s.rotation + 1 + static_cast<int>(x % 3)) % steps(s); did = "the rhythm turned"; break;
                case 1:
                    if (drawnOf(s)) {
                        int free[32], nf = 0;
                        for (int i = 1; i < steps(s); ++i) if (!((s.drawn >> i) & 1U)) free[nf++] = i;
                        if (nf > 1) { s.drawn |= 1U << free[x % static_cast<uint32_t>(nf)]; did = "a note added to the rhythm"; }
                    } else if (s.pulses < steps(s) - 1) { ++s.pulses; did = "a note added to the rhythm"; }
                    break;
                case 2:
                    if (drawnOf(s)) {
                        int set[32], ns = 0;
                        for (int i = 1; i < steps(s); ++i) if ((s.drawn >> i) & 1U) set[ns++] = i;   // the downbeat stays
                        if (ns > 2) { s.drawn &= ~(1U << set[x % static_cast<uint32_t>(ns)]); did = "a note taken out of the rhythm"; }
                    } else if (s.pulses > 3) { --s.pulses; did = "a note taken out of the rhythm"; }
                    break;
                case 3: {
                    if (s.vocab.size() < 2) break;
                    if (s.order.empty()) for (std::size_t i = 0; i < s.vocab.size() && s.order.size() < s.order.capacity(); ++i) s.order.push_back(static_cast<uint8_t>(i));
                    const std::size_t at = x % s.order.size();
                    const uint8_t to = static_cast<uint8_t>((s.order[at] + 1 + (x >> 8) % (s.vocab.size() - 1)) % s.vocab.size());
                    s.order[at] = to; did = "a note of the line changed"; break;
                }
                case 4:
                    if (s.accents.size() < 2) break;
                    std::rotate(s.accents.begin(), s.accents.begin() + 1, s.accents.end()); did = "the accents moved"; break;
                case 5: {
                    if (s.octaves.empty()) for (int i = 0; i < 3; ++i) s.octaves.push_back(0);
                    const std::size_t at = x % s.octaves.size();
                    s.octaves[at] = static_cast<int8_t>(s.octaves[at] != 0 ? 0 : ((x >> 8) & 1 ? 1 : -1));
                    did = s.octaves[at] ? "a note an octave away" : "a note back in its octave"; break;
                }
                case 6: {
                    if (s.vocab.size() >= 6) break;
                    for (int8_t d : wider) if (std::find(s.vocab.begin(), s.vocab.end(), d) == s.vocab.end()) { s.vocab.push_back(d); did = "a note more"; break; }
                    break;
                }
                case 7:
                    if (s.vocab.size() <= 2) break;
                    s.vocab.pop_back();
                    for (auto& o : s.order) if (o >= s.vocab.size()) o = static_cast<uint8_t>(o % s.vocab.size());
                    did = "a note fewer"; break;
                case 8:
                    if (s.syncopation < 700) { s.syncopation += 350; did = "more syncopated"; }
                    else { s.syncopation = 0; did = "on the beat again"; }
                    break;
            }
            if (did) {                                                   // only a change that is heard
                ostinatoPattern(s, *after);
                if (*after == *before) { s = was; continue; }
                if (what) *what = did;
                break;
            }
        }
    }
    return s;
}

} // namespace genseq
