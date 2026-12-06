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
    for (int i = 0; i < n; ++i) e[i] = (i * k) % n < k ? 1 : 0;                 // evenly spread, the first on the downbeat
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
    if (s.delaySteps > 0 && s.delayRepeats > 0) {                            // room for the echoes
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

void ostinatoPattern(const OstinatoSpec& s, Pattern& p) {
    p = Pattern{};
    const int n = steps(s);
    uint8_t on[32]{};
    ostinatoOnsets(s, on);
    p.rhythm.length = static_cast<uint16_t>(n);
    for (int i = 0; i < n; ++i) p.rhythm.at(i) = {on[i] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1, 1};
    const int pc = std::min(ostinatoPitchCycle(s), kMaxSteps);
    p.pitch.length = static_cast<uint16_t>(pc);
    p.pitch.advance = AdvanceMode::PerTrigger;
    for (int i = 0; i < pc; ++i) { PitchStep st; st.notes.push_back(ostinatoPitch(s, i)); p.pitch.at(i) = st; }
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
    const int64_t notes = lcm64(ostinatoPitchCycle(s), s.accents.empty() ? 1 : static_cast<int64_t>(s.accents.size()));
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
    int note = 0;
    for (int t = 0; t < count && out.notes.size() < static_cast<std::size_t>(kPhraseNotes); ++t) {
        if (!on[t % n]) continue;
        int next = t + 1;
        while (next < count && !on[next % n]) ++next;
        const PitchRef r = ostinatoPitch(s, note);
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
                case 1: if (s.pulses < steps(s) - 1) { ++s.pulses; did = "a note added to the rhythm"; } break;
                case 2: if (s.pulses > 3) { --s.pulses; did = "a note taken out of the rhythm"; } break;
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
