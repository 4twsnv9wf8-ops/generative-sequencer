// genseq — phrases (see phrase.hpp).
#include "genseq/phrase.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdlib>
#include "genseq/random.hpp"

namespace genseq {
namespace {

using Notes = FixedVector<PhraseNote, kPhraseNotes>;
struct Slot { int at = 0, len = 1; };
using Cell = FixedVector<Slot, 64>;

int clampi(int x, int lo, int hi) { return x < lo ? lo : (x > hi ? hi : x); }

// How strong a position is in the bar: the downbeat, the half bar, beats, eighths, the rest.
// Positions in ticks.
int strength(int at, int bar, int unit) {
    if (bar > 0 && at % bar == 0) return 5;
    if (unit == 8 && bar > 0) {                                   // eighths in groups of three, the last one or two of two
        const int e = kPhraseTPQ / 2, n = bar / e, x = at % bar;
        if (x % e != 0) return x % kPhrase16 == 0 ? 1 : 0;
        const int k = x / e, threes = n % 3 == 0 ? n / 3 : (n % 3 == 1 ? std::max(0, n / 3 - 1) : n / 3);
        const bool group = k < 3 * threes ? k % 3 == 0 : (k - 3 * threes) % 2 == 0;
        if (!group) return 2;
        return n % 6 == 0 && n >= 12 && k == n / 2 ? 4 : 3;
    }
    if (bar % (8 * kPhrase16) == 0 && at % (bar / 2) == 0) return 4;
    if (at % kPhraseTPQ == 0) return 3;
    if (at % (2 * kPhrase16) == 0) return 2;
    if (at % kPhrase16 == 0) return 1;
    return 0;
}

struct Durations { std::array<uint32_t, 9> w{}; int restPermille = 0; };   // weight of each length 0 … 8 sixteenths
Durations durations(PhraseKind k, PhraseCharacter c) {
    Durations d;
    auto set = [&](std::initializer_list<std::pair<int, uint32_t>> l, int rest) { for (auto [n, x] : l) d.w[static_cast<std::size_t>(n)] = x; d.restPermille = rest; };
    if (k == PhraseKind::Bass) {
        if (c == PhraseCharacter::Driving) set({{1, 1}, {2, 6}, {4, 2}}, 40);
        else if (c == PhraseCharacter::Sparse) set({{4, 1}, {6, 2}, {8, 3}}, 250);
        else set({{4, 3}, {8, 4}, {6, 1}}, 60);
        return d;
    }
    if (k == PhraseKind::Ostinato) {
        if (c == PhraseCharacter::Driving) set({{1, 4}, {2, 6}}, 40);
        else if (c == PhraseCharacter::Sparse) set({{2, 3}, {4, 3}}, 200);
        else set({{2, 6}, {4, 2}, {1, 1}}, 50);
        return d;
    }
    switch (c) {
        case PhraseCharacter::Contemplative: set({{2, 2}, {4, 5}, {6, 2}, {8, 3}}, 120); break;
        case PhraseCharacter::Driving: set({{1, 3}, {2, 6}, {3, 2}, {4, 1}}, 70); break;
        case PhraseCharacter::Sparse: set({{2, 2}, {3, 2}, {4, 3}, {6, 2}, {8, 1}}, 380); break;
        case PhraseCharacter::Tender: set({{1, 1}, {2, 5}, {3, 2}, {4, 4}, {6, 1}}, 70); break;
        case PhraseCharacter::Count: break;
    }
    return d;
}

// A rhythm cell of `len` sixteenths: onsets and lengths, rests as gaps. It begins with a note.
void rhythmCell(PhraseKind k, PhraseCharacter c, int len, Rng& r, Cell& out) {
    const Durations d = durations(k, c);
    for (int attempt = 0; attempt < 8; ++attempt) {          // two notes at least, where there is room
    out.clear();
    int t = 0;
    while (t < len && !out.full()) {
        int n = r.weighted(d.w);
        if (n <= 0) n = 2;
        // keep onsets on the grid of their length: a long note does not start on a weak sixteenth
        if (n >= 4 && t % 2) n = 1;
        n = std::min(n, len - t);
        const bool rest = t > 0 && r.chance(probFromPermille(d.restPermille));
        if (!rest) out.push_back({t, n});
        t += n;
    }
    if (out.size() >= 2 || len < 4) break;
    }
    if (out.empty()) out.push_back({0, len});
    if (out.size() == 1 && len >= 4) { const int h = len / 2; out[0] = {0, h}; out.push_back({h, len - h}); }
}

struct Style { int vel, spread, gate; };
Style style(PhraseCharacter c) {
    switch (c) {
        case PhraseCharacter::Contemplative: return {72, 6, 950};
        case PhraseCharacter::Driving: return {86, 6, 560};
        case PhraseCharacter::Sparse: return {64, 8, 820};
        case PhraseCharacter::Tender: return {68, 5, 990};
        case PhraseCharacter::Count: break;
    }
    return {72, 6, 900};
}

// Contour archetypes: where the line wants to be, 0 … 1000, at 0 … 1000 through it.
int contour(int arche, int x) {
    const int tri = 1000 - std::abs(2 * x - 1000);
    switch (arche) {
        case 0: return tri;                                   // arch
        case 1: return 1000 - x;                              // descent
        case 2: return x;                                     // ascent
        case 3: return 1000 - std::abs(2 * ((2 * x) % 1000) - 1000);   // two waves
        default: return -tri;                                 // valley
    }
}

// Pitches for n notes following an archetype: mostly steps, a leap where the contour asks for one.
void line(int n, int start, int arche, int amp, int maxLeap, Rng& r, FixedVector<int, 64>& out) {
    out.clear();
    int prev = start;
    for (int i = 0; i < n && !out.full(); ++i) {
        if (i == 0) { out.push_back(start); continue; }
        const int x = n > 1 ? i * 1000 / (n - 1) : 0;
        const int base = arche == 1 ? start - amp : start;
        const int target = base + (amp * contour(arche, x) + (contour(arche, x) >= 0 ? 500 : -500)) / 1000;
        int step = clampi(target - prev, -maxLeap, maxLeap);
        if (step == 0 && r.chance(probFromPermille(450))) step = r.chance(probFromPermille(500)) ? 1 : -1;   // not stuck on one note
        else if (r.chance(probFromPermille(200))) step += r.chance(probFromPermille(500)) ? 1 : -1;       // a neighbour, not the shortest way
        step = clampi(step, -maxLeap, maxLeap);
        prev += step;
        out.push_back(prev);
    }
}

int velocity(const Style& s, int at, int bar, int unit, bool accents, Rng& r) {   // at, bar in sixteenths
    int v = s.vel + r.range(-s.spread, s.spread);
    const int st = strength(at * kPhrase16, bar * kPhrase16, unit);
    if (st >= 4) v += 6;
    else if (st <= 1) v -= 4;
    if (accents && st >= 3) v += 10;
    return clampi(v, 30, 124);
}

void push(Notes& out, int degree, int at, int len, int vel, int gate) {
    if (out.full() || len <= 0) return;
    PhraseNote n;
    n.degree = static_cast<int16_t>(degree);
    n.at = at * kPhrase16;                     // the generator thinks in sixteenths
    n.len = len * kPhrase16;
    n.vel = static_cast<uint8_t>(vel);
    n.gate = static_cast<uint16_t>(gate);
    out.push_back(n);
}

int nearestTonic(int d) { const int o = (d >= 0 ? d + 3 : d - 3) / 7; return o * 7; }   // 0, ±7 … whichever is nearer

// --- the three kinds of material -------------------------------------------------------------------
void motif(PhraseCharacter ch, int T, int bar, int unit, Rng& shape, Rng& surf, Notes& out) {
    const Style st = style(ch);
    const int cellLen = T <= bar ? std::max(2, bar / 2) : (T >= 8 * bar ? 2 * bar : bar);
    const int segs = std::max(1, T / cellLen);
    Cell a, b;
    rhythmCell(PhraseKind::Motif, ch, cellLen, shape, a);
    rhythmCell(PhraseKind::Motif, ch, cellLen, shape, b);
    const int arche = static_cast<int>(shape.below(5));
    const int amp = ch == PhraseCharacter::Sparse ? 5 : (ch == PhraseCharacter::Contemplative ? 4 : 3);
    const int maxLeap = ch == PhraseCharacter::Tender ? 2 : 3;
    static constexpr std::array<int, 4> starts{0, 2, 4, 4};
    const int start = arche == 1 ? 4 + 3 * static_cast<int>(surf.below(2)) : (arche == 4 ? 4 : starts[surf.below(4)]);
    FixedVector<int, 64> la, lb;
    line(static_cast<int>(a.size()), start, arche, amp, maxLeap, surf, la);
    line(static_cast<int>(b.size()), start + 2, static_cast<int>(surf.below(5)), amp, maxLeap, surf, lb);
    static constexpr std::array<int, 3> open{4, 1, 2};
    for (int s = 0; s < segs; ++s) {
        const bool last = s == segs - 1, isB = segs >= 4 && s == segs / 2;
        const Cell& c = isB ? b : a;
        FixedVector<int, 64> p = isB ? lb : la;
        const int n = static_cast<int>(p.size());
        if (last && n) {                                                  // the close: the tonic, approached by step
            int sum = 0;
            for (int i = 0; i < n; ++i) sum += p[static_cast<std::size_t>(i)];
            const int t = nearestTonic((2 * sum + n) / (2 * n));          // the tonic in the line's own register
            p[static_cast<std::size_t>(n - 1)] = t;
            if (n >= 2 && std::abs(p[static_cast<std::size_t>(n - 2)] - t) > 2) p[static_cast<std::size_t>(n - 2)] = t + (p[static_cast<std::size_t>(n - 2)] > t ? 1 : -1);
        } else if (!isB && (s > 0 || ((p[static_cast<std::size_t>(n - 1)] % 7 + 7) % 7) == 0) && n) {   // a′ (or a closing too soon): left open
            int o = open[surf.below(3)];
            if (o == p[static_cast<std::size_t>(n - 1)]) o = open[(surf.below(2) + 1) % 3];
            p[static_cast<std::size_t>(n - 1)] = o;
        }
        for (std::size_t i = 0; i < c.size(); ++i) {
            const int at = s * cellLen + c[i].at;
            push(out, p[i], at, c[i].len, velocity(st, at, bar, unit, ch == PhraseCharacter::Driving, surf), st.gate);
        }
    }
}

void ostinato(PhraseCharacter ch, int T, int bar, Rng& shape, Rng& surf, Notes& out) {
    const Style st = style(ch);
    const int cellLen = (ch == PhraseCharacter::Contemplative || ch == PhraseCharacter::Sparse) ? bar : std::max(2, bar / 2);
    Cell c;
    rhythmCell(PhraseKind::Ostinato, ch, std::min(cellLen, T), shape, c);
    static constexpr std::array<std::array<int, 4>, 6> vocab{{{0, 2, 4, 2}, {0, 4, 7, 4}, {0, 2, 4, 7}, {0, 1, 4, 1}, {0, 4, 5, 4}, {-3, 0, 2, 0}}};
    const auto& v = vocab[shape.below(vocab.size())];
    const int figure = static_cast<int>(shape.below(4));               // up, down, pedal between, zigzag
    const int size = 3 + static_cast<int>(surf.below(2));               // three or four of the words
    FixedVector<int, 64> p;
    for (std::size_t i = 0; i < c.size(); ++i) {
        const int k = static_cast<int>(i);
        int d = 0;
        switch (figure) {
            case 0: d = v[static_cast<std::size_t>(k % size)]; break;
            case 1: d = v[static_cast<std::size_t>((size - 1) - k % size)]; break;
            case 2: d = k % 2 ? v[static_cast<std::size_t>(1 + (k / 2) % (size - 1))] : v[0]; break;
            default: { const int z = k % (2 * size - 2); d = v[static_cast<std::size_t>(z < size ? z : 2 * size - 2 - z)]; }
        }
        p.push_back(d);
    }
    // accents in threes against the bar (3 + 3 + 2), the ostinato's pulse
    const int reps = std::max(1, T / std::max(1, cellLen));
    const int moved = static_cast<int>(surf.below(std::max<std::size_t>(1, c.size())));   // the one note displaced, late on
    for (int r = 0; r < reps; ++r)
        for (std::size_t i = 0; i < c.size(); ++i) {
            const int at = r * cellLen + c[i].at;
            if (at >= T) break;
            int d = p[i];
            if (reps >= 4 && r == reps - 1 && static_cast<int>(i) == moved) d += 7;
            int vel = st.vel + surf.range(-st.spread / 2, st.spread / 2);
            if ((at % 8) == 0 || (at % 8) == 3 || (at % 8) == 6) vel += 14;
            else vel -= 6;
            push(out, d, at, c[i].len, clampi(vel, 30, 124), st.gate);
        }
}

void bass(PhraseCharacter ch, int T, int bar, int unit, Rng& shape, Rng& surf, Notes& out) {
    const Style st = style(ch);
    static constexpr std::array<std::array<int, 4>, 6> plans{{{0, 0, 0, 0}, {0, -2, -4, -3}, {0, 0, 3, 4}, {0, 5, 3, 4}, {0, -1, -2, -3}, {0, 3, 0, 4}}};
    const auto& plan = plans[shape.below(plans.size())];
    Cell c;
    rhythmCell(PhraseKind::Bass, ch, bar, shape, c);
    const bool octaves = ch == PhraseCharacter::Driving && surf.chance(probFromPermille(600));
    const int bars = std::max(1, T / bar);
    for (int b = 0; b < bars; ++b) {
        const int root = plan[static_cast<std::size_t>(b % 4)] - 7;
        const int next = plan[static_cast<std::size_t>((b + 1) % 4)] - 7;
        for (std::size_t i = 0; i < c.size(); ++i) {
            int d = root;
            if (octaves && i % 2 == 1) d += 7;
            else if (i + 1 == c.size() && c.size() > 1 && ch == PhraseCharacter::Tender && next != root) d = next + (next > root ? -1 : 1);   // passing into the next bar
            else if (i > 0 && !octaves && surf.chance(probFromPermille(150))) d = root + 4;                                               // the fifth
            const int at = b * bar + c[i].at;
            push(out, d, at, c[i].len, velocity(st, at, bar, unit, ch == PhraseCharacter::Driving, surf), st.gate);
        }
    }
}

int totalOf(int bars, int bar) { return clampi(bars, 1, kPhraseMaxBars) * bar; }

void sortNotes(Notes& n) {
    std::sort(&n[0], &n[0] + n.size(), [](const PhraseNote& a, const PhraseNote& b) { return a.at < b.at; });
}

// Each note sounds at most until the next onset or the phrase's end.
void tidy(Phrase& p) {
    if (p.notes.empty()) return;
    sortNotes(p.notes);
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const int end = i + 1 < p.notes.size() ? p.notes[i + 1].at : p.length;
        p.notes[i].len = clampi(p.notes[i].len, 1, std::max(1, end - p.notes[i].at));
    }
}

} // namespace

void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, uint32_t shapeSeed, uint32_t surfaceSeed, Phrase& out) {
    phraseGenerate(kind, ch, bars, beatsPerBar, 4, shapeSeed, surfaceSeed, out);
}

int phraseStrength(int at, int bar, int unit) { return strength(at, bar, unit); }

void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, int beatUnit, uint32_t shapeSeed, uint32_t surfaceSeed, Phrase& out) {
    out = Phrase{};
    out.kind = kind; out.character = ch;
    const int unit = beatUnit == 8 ? 8 : 4;
    out.unit = static_cast<uint8_t>(unit);
    const int bar16 = unit == 8 ? clampi(beatsPerBar, 4, 16) * 2 : clampi(beatsPerBar, 2, 8) * 4;
    const int T = totalOf(bars, bar16);
    out.bar = bar16 * kPhrase16;
    out.length = T * kPhrase16;
    out.shape = shapeSeed; out.surface = surfaceSeed;
    Rng shape(shapeSeed, streamId(static_cast<uint64_t>(kind) * 16 + static_cast<uint64_t>(ch), "phrase/shape"));
    Rng surf(surfaceSeed, streamId(shapeSeed, "phrase/surface"));
    switch (kind) {
        case PhraseKind::Ostinato: ostinato(ch, T, bar16, shape, surf, out.notes); break;
        case PhraseKind::Bass: bass(ch, T, bar16, unit, shape, surf, out.notes); break;
        default: motif(ch, T, bar16, unit, shape, surf, out.notes); break;
    }
    tidy(out);
}

void phraseMore(const Phrase& in, uint32_t surface, Phrase& out) {
    const int unit = in.unit == 8 ? 8 : 4, beats = std::max(2, in.bar / (16 * kPhrase16 / unit));
    phraseGenerate(in.kind, in.character, std::max(1, in.bars()), beats, unit, in.shape, surface, out);
}

const char* phraseDevName(PhraseDev d) {
    switch (d) {
        case PhraseDev::Sequence: return "Sequence";
        case PhraseDev::Ornament: return "Ornament";
        case PhraseDev::TurnedEnding: return "Turned ending";
        case PhraseDev::Fragment: return "Fragment";
        case PhraseDev::NewEnding: return "New ending";
        case PhraseDev::Octave: return "Octave";
        case PhraseDev::Rhythm: return "Rhythm";
        case PhraseDev::Count: break;
    }
    return "";
}

namespace {
bool develop(PhraseDev op, Phrase& p, Rng& r) {
    Notes& n = p.notes;
    const int N = static_cast<int>(n.size()), T = p.length;
    if (N == 0) return false;
    switch (op) {
        case PhraseDev::Sequence: {                     // the second half again, a step or two away
            const int d = std::array<int, 4>{1, -1, 2, -2}[r.below(4)];
            bool any = false;
            for (auto& x : n) if (x.at >= T / 2 && &x != &n[n.size() - 1]) { x.degree = static_cast<int16_t>(x.degree + d); any = true; }
            return any;
        }
        case PhraseDev::Ornament: {                     // a long note turns to its neighbour and back
            FixedVector<int, kPhraseNotes> c;
            for (int i = 0; i + 1 < N; ++i) if (n[static_cast<std::size_t>(i)].len >= 4 * kPhrase16) c.push_back(i);
            if (c.empty() || n.full()) return false;
            const int i = c[r.below(c.size())];
            PhraseNote a = n[static_cast<std::size_t>(i)], b = a;
            const int half = a.len / (2 * kPhrase16) * kPhrase16;          // on the sixteenth grid
            a.len = half;
            b.at = a.at + half;
            b.len = n[static_cast<std::size_t>(i)].len - half;
            b.degree = static_cast<int16_t>(a.degree + (r.chance(probFromPermille(500)) ? 1 : -1));
            b.vel = static_cast<uint8_t>(std::max(30, a.vel - 8));
            n[static_cast<std::size_t>(i)] = a;
            n.push_back(b);
            sortNotes(n);
            return true;
        }
        case PhraseDev::TurnedEnding: {                 // the last quarter mirrored about where it starts
            int first = -1;
            for (int i = 0; i < N; ++i) if (n[static_cast<std::size_t>(i)].at >= T * 3 / 4) { first = i; break; }
            if (first < 0 || first >= N - 1) return false;
            const int pivot = n[static_cast<std::size_t>(first)].degree;
            bool any = false;
            for (int i = first + 1; i < N; ++i) {
                auto& x = n[static_cast<std::size_t>(i)];
                const int d = 2 * pivot - x.degree;
                if (d != x.degree) { x.degree = static_cast<int16_t>(d); any = true; }
            }
            return any;
        }
        case PhraseDev::Fragment: {                     // the opening's first gesture closes the phrase
            const int q = std::max(2 * kPhrase16, T / 4 / kPhrase16 * kPhrase16);
            Notes head, keep;
            for (const auto& x : n) { if (x.at < q) head.push_back(x); if (x.at < T - q) keep.push_back(x); }
            if (head.empty() || head.size() == static_cast<std::size_t>(N)) return false;
            const int shift = r.chance(probFromPermille(500)) ? 0 : -1;
            for (auto x : head) { x.at = x.at + T - q; x.degree = static_cast<int16_t>(x.degree + shift); keep.push_back(x); }
            bool same = keep.size() == n.size();
            for (std::size_t i = 0; same && i < n.size(); ++i) same = keep[i] == n[i];
            if (same) return false;
            n = keep;
            return true;
        }
        case PhraseDev::NewEnding: {                    // it lands somewhere else
            static constexpr std::array<int, 5> to{0, 2, 4, -3, 7};
            auto& x = n[n.size() - 1];
            const int base = nearestTonic(x.degree);
            for (int k = 0; k < 5; ++k) {
                const int d = base + to[(r.below(5) + static_cast<uint64_t>(k)) % 5];
                if (d != x.degree) { x.degree = static_cast<int16_t>(d); return true; }
            }
            return false;
        }
        case PhraseDev::Octave: {                       // one inner note leaps an octave
            if (N < 3) return false;
            const int i = 1 + static_cast<int>(r.below(static_cast<uint64_t>(N - 2)));
            auto& x = n[static_cast<std::size_t>(i)];
            x.degree = static_cast<int16_t>(x.degree + (x.degree < 2 ? 7 : -7));
            return true;
        }
        case PhraseDev::Rhythm: {                       // two notes become one, or one becomes two
            if (N >= 3 && r.chance(probFromPermille(500))) {
                const int i = static_cast<int>(r.below(static_cast<uint64_t>(N - 2)));
                auto& a = n[static_cast<std::size_t>(i)];
                const auto& b = n[static_cast<std::size_t>(i + 1)];
                a.len = b.at + b.len - a.at;
                n.erase_at(static_cast<std::size_t>(i + 1));
                return true;
            }
            for (int k = 0; k < N; ++k) {
                const int i = static_cast<int>((r.below(static_cast<uint64_t>(N)) + static_cast<uint64_t>(k)) % static_cast<uint64_t>(N));
                auto& a = n[static_cast<std::size_t>(i)];
                if (a.len < 2 * kPhrase16 || n.full()) continue;
                PhraseNote b = a;
                const int half = a.len / (2 * kPhrase16) * kPhrase16;
                a.len = half;
                b.at = a.at + half;
                b.len = b.len - half;
                n.push_back(b);
                sortNotes(n);
                return true;
            }
            return false;
        }
        case PhraseDev::Count: break;
    }
    return false;
}
} // namespace

PhraseDev phraseDevelop(const Phrase& in, uint32_t seed, Phrase& out) {
    Rng r(seed, streamId(in.shape ^ in.surface, "phrase/develop"));
    const int k = static_cast<int>(PhraseDev::Count);
    const int first = static_cast<int>(r.below(static_cast<uint64_t>(k)));
    for (int j = 0; j < k; ++j) {
        out = in;
        const auto op = static_cast<PhraseDev>((first + j) % k);
        if (develop(op, out, r) && !(out == in)) { tidy(out); return op; }
    }
    out = in;
    return PhraseDev::Count;
}

bool phraseSimplify(const Phrase& in, Phrase& out) {
    out = in;
    Notes& n = out.notes;
    const int N = static_cast<int>(n.size());
    if (N <= 2) return false;
    int hi = 0, lo = 0;
    for (int i = 1; i < N; ++i) {
        if (n[static_cast<std::size_t>(i)].degree > n[static_cast<std::size_t>(hi)].degree) hi = i;
        if (n[static_cast<std::size_t>(i)].degree < n[static_cast<std::size_t>(lo)].degree) lo = i;
    }
    // the weakest third go: by metric position, then shortness; first, last and the extremes stay
    struct Cand { int i, score; };
    FixedVector<Cand, kPhraseNotes> c;
    for (int i = 1; i < N - 1; ++i) {
        if (i == hi || i == lo) continue;
        const auto& x = n[static_cast<std::size_t>(i)];
        c.push_back({i, strength(x.at, out.bar, out.unit) * 100000 + x.len});
    }
    if (c.empty()) return false;
    std::sort(&c[0], &c[0] + c.size(), [](const Cand& a, const Cand& b) { return a.score < b.score || (a.score == b.score && a.i > b.i); });
    const int drop = std::min(static_cast<int>(c.size()), std::max(1, N / 3));
    std::array<bool, kPhraseNotes> gone{};
    for (int k = 0; k < drop; ++k) gone[static_cast<std::size_t>(c[static_cast<std::size_t>(k)].i)] = true;
    Notes kept;
    for (int i = 0; i < N; ++i) {
        const auto& x = n[static_cast<std::size_t>(i)];
        if (gone[static_cast<std::size_t>(i)]) {                            // the note before sounds on through it
            if (!kept.empty()) kept[kept.size() - 1].len = x.at + x.len - kept[kept.size() - 1].at;
            continue;
        }
        kept.push_back(x);
    }
    n = kept;
    tidy(out);
    return true;
}

void phraseAnswer(const Phrase& in, Phrase& out) {
    out = in;
    if (in.notes.empty()) return;
    const int T = in.length;
    const bool grow = 2 * T <= kPhraseMaxBars * in.bar && 2 * in.notes.size() <= static_cast<std::size_t>(kPhraseNotes);
    const int half = grow ? T : T / 2;
    Notes q, a;
    for (const auto& x : in.notes) if (x.at < half) q.push_back(x);
    if (q.empty()) return;
    // the question stays open: it does not end on the tonic
    auto& ql = q[q.size() - 1];
    if (ql.degree % 7 == 0) ql.degree = static_cast<int16_t>(ql.degree + (ql.degree <= 0 ? 4 : -3));
    // the answer: the question's rhythm, its second half turned toward the tonic
    for (std::size_t i = 0; i < q.size(); ++i) {
        PhraseNote x = q[i];
        x.at = x.at + half;
        if (q[i].at >= half / 2) x.degree = static_cast<int16_t>(x.degree - 1);
        a.push_back(x);
    }
    auto& al = a[a.size() - 1];
    al.degree = static_cast<int16_t>(nearestTonic(q[q.size() - 1].degree));
    al.len = std::max(al.len, std::min(4 * kPhrase16, 2 * half - al.at));
    if (a.size() >= 2) {
        auto& ap = a[a.size() - 2];
        if (std::abs(ap.degree - al.degree) > 2) ap.degree = static_cast<int16_t>(al.degree + (ap.degree > al.degree ? 1 : -1));
    }
    out.notes = q;
    for (const auto& x : a) out.notes.push_back(x);
    out.length = 2 * half;
    tidy(out);
}

// --- in time and rhythm (docs/TERRITORY.md) ------------------------------------------------------------------
bool phraseDevelopStep(const Phrase& in, PhraseDev step, uint32_t seed, Phrase& out) {
    out = in;
    if (step == PhraseDev::Count) return false;
    Rng r(seed, streamId(in.shape ^ in.surface, "phrase/step"));
    if (develop(step, out, r) && !(out == in)) { tidy(out); return true; }
    out = in;
    return false;
}

bool phraseScale(const Phrase& in, int num, int den, bool restate, Phrase& out) {
    out = in;
    if (num <= 0 || den <= 0 || num == den || num * 4 < den || num > 4 * den || in.notes.empty()) return false;
    const int64_t bar = std::max(1, in.bar);
    const int64_t scaled = static_cast<int64_t>(in.length) * num / den;
    int64_t len = std::clamp<int64_t>((scaled + bar - 1) / bar * bar, bar, static_cast<int64_t>(kPhraseMaxBars) * bar);
    Notes n;
    for (auto x : in.notes) {
        const int64_t at = static_cast<int64_t>(x.at) * num / den;
        if (at >= len) break;
        x.at = static_cast<int32_t>(at);
        x.len = static_cast<int32_t>(std::max<int64_t>(1, static_cast<int64_t>(x.len) * num / den));
        n.push_back(x);
    }
    if (restate && num < den) {                                         // stated again until the length is filled
        const int64_t span = std::max<int64_t>(1, scaled), target = in.length;
        Notes m = n;
        for (int64_t off = span; off < target; off += span)
            for (auto x : n) {
                if (x.at + off >= target || m.full()) break;
                x.at = static_cast<int32_t>(x.at + off);
                m.push_back(x);
            }
        n = m;
        len = target;
    }
    out.notes = n;
    out.length = static_cast<int32_t>(len);
    tidy(out);
    return !(out == in);
}

bool phraseSyncopate(const Phrase& in, uint32_t seed, Phrase& out) {
    out = in;
    Notes& n = out.notes;
    const int e = kPhraseTPQ / 2;
    FixedVector<int, kPhraseNotes> c;
    for (int i = 1; i < static_cast<int>(n.size()); ++i) {
        const auto& x = n[static_cast<std::size_t>(i)];
        if (strength(x.at, in.bar, in.unit) >= 3 && x.at - e > n[static_cast<std::size_t>(i - 1)].at) c.push_back(i);
    }
    if (c.empty()) return false;
    Rng r(seed, streamId(in.shape ^ in.surface, "phrase/syncopate"));
    const int k = std::max(1, static_cast<int>(c.size()) / 2);
    for (int j = 0; j < k; ++j) {
        const int pick = j + static_cast<int>(r.below(static_cast<uint64_t>(static_cast<int>(c.size()) - j)));
        std::swap(c[static_cast<std::size_t>(j)], c[static_cast<std::size_t>(pick)]);
        auto& x = n[static_cast<std::size_t>(c[static_cast<std::size_t>(j)])];
        x.at -= e;
        x.len += e;
    }
    tidy(out);
    return !(out == in);
}

bool phraseDisplace(const Phrase& in, int ticks, Phrase& out) {
    out = in;
    const int T = in.length;
    if (T <= 0 || in.notes.empty()) return false;
    const int d = ((ticks % T) + T) % T;
    if (d == 0) return false;
    for (auto& x : out.notes) x.at = (x.at + d) % T;
    tidy(out);
    return !(out == in);
}

void phraseToPattern(const Phrase& ph, Pattern& p) {
    const int S = kPhraseStepTicks;
    const int n = clampi((ph.length + S / 2) / S, 1, kMaxSteps);
    p = Pattern{};
    p.pitch.length = 0;
    p.pitch.advance = AdvanceMode::PerTrigger;
    p.rhythm.length = p.velocity.length = p.artic.length = static_cast<uint16_t>(n);
    p.velocity.advance = p.artic.advance = AdvanceMode::PerStep;
    p.prob.length = 1; p.prob.at(0).threshold = kProbOne;
    for (int i = 0; i < n; ++i) { p.rhythm.at(i) = {RhythmStep::Type::Rest, 1, 1}; p.velocity.at(i) = {72, false}; p.artic.at(i).gatePermille = 900; }
    for (const auto& x : ph.notes) {
        const int k = (x.at + S / 2) / S;                                   // to the nearest step
        if (k < 0 || k >= n || p.pitch.length >= kMaxSteps || p.rhythm.at(k).type == RhythmStep::Type::Trigger) continue;
        const int span = std::max(1, (x.len + S / 2) / S);
        PitchRef r; r.degree = x.degree; r.alteration = x.alter;
        PitchStep s; s.notes.push_back(r);
        p.pitch.steps[p.pitch.length++] = s;
        p.rhythm.at(k) = {RhythmStep::Type::Trigger, 1, 1};
        p.velocity.at(k) = {x.vel, x.vel >= 100};
        for (int j = k + 1; j < std::min(n, k + span); ++j) if (p.rhythm.at(j).type == RhythmStep::Type::Rest) p.rhythm.at(j).type = RhythmStep::Type::Tie; else break;
        p.artic.at(k).gatePermille = static_cast<uint16_t>(clampi(x.gate, 20, 1000));
    }
    if (p.pitch.length == 0) { p.pitch.length = 1; }
}

// The curve is read as the phrase's overall shape, not note by note: the span's line is moved onto the curve, and
// half of its own local detail (neighbour notes, turns, small returns) rides on top, so a rising gesture gives a
// phrase that rises overall without every note being higher than the last. Leaps are bounded by the curve's own
// movement and recovered by step; a span that ends the phrase ends on a stable degree (tonic, third or fifth).
bool phraseContour(const Phrase& in, int from, int to, const float* curve, int n, uint32_t seed, Phrase& out) {
    out = in;
    if (!curve || n < 1 || to <= from) return false;
    int lo = 1 << 30, hi = -(1 << 30), sum = 0, m = 0;
    for (const auto& x : in.notes) {
        lo = std::min<int>(lo, x.degree); hi = std::max<int>(hi, x.degree);
        if (x.at >= from && x.at < to) { sum += x.degree; ++m; }
    }
    if (m == 0) return false;
    auto height = [&](int t) {                                           // the curve where the note begins
        const float u = std::clamp(static_cast<float>(t - from) / static_cast<float>(to - from), 0.0f, 1.0f) * static_cast<float>(n - 1);
        const int i = std::min(static_cast<int>(u), n - 1), j = std::min(i + 1, n - 1);
        const float f = u - static_cast<float>(i);
        return std::clamp(curve[i] + (curve[j] - curve[i]) * f, 0.0f, 1.0f);
    };
    const int width = std::max(7, hi - lo + 2);                            // at least an octave to move in
    const float base = static_cast<float>(sum) / static_cast<float>(m) - static_cast<float>(width) / 2.0f;
    // the span's own line (a straight fit through its degrees) and each note's detail around it
    float mi = 0, md = 0;
    { int k = 0; for (const auto& x : in.notes) if (x.at >= from && x.at < to) { mi += static_cast<float>(k++); md += static_cast<float>(x.degree); } }
    mi /= static_cast<float>(m); md /= static_cast<float>(m);
    float sxy = 0, sxx = 0;
    { int k = 0; for (const auto& x : in.notes) if (x.at >= from && x.at < to) { const float dx = static_cast<float>(k++) - mi; sxy += dx * (static_cast<float>(x.degree) - md); sxx += dx * dx; } }
    const float slope = sxx > 0 ? sxy / sxx : 0.0f;
    const bool ends = !in.notes.empty() && in.notes[in.notes.size() - 1].at >= from && in.notes[in.notes.size() - 1].at < to;
    uint32_t r = seed * 2654435761U + 0x9e3779b9U;
    int prev = 0, leap = 0; float prevT = 0; int k = 0;
    for (std::size_t idx = 0; idx < out.notes.size(); ++idx) {
        auto& x = out.notes[idx];
        if (x.at < from || x.at >= to) continue;
        const float target = base + height(x.at) * static_cast<float>(width);
        const float detail = static_cast<float>(x.degree) - (md + slope * (static_cast<float>(k) - mi));
        int d = static_cast<int>(std::lround(target + 0.5f * detail));
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        if (seed && r % 3 == 0) d += (r >> 8) & 1 ? 1 : -1;                  // a choice the curve allows
        if (k > 0) {
            const float move = target - prevT;
            const int most = std::max(4, static_cast<int>(std::ceil(std::abs(move))) + 1);
            if (d - prev > most) d = prev + most;                           // no leap wider than the curve asks
            if (prev - d > most) d = prev - most;
            if (d == prev && std::abs(move) >= 0.75f) d = prev + (move > 0 ? 1 : -1);   // the curve moves: so does the line
            if (std::abs(leap) >= 4 && std::abs(move) < 1.0f) d = prev + (leap > 0 ? -1 : 1);   // a leap, then a step back
        }
        if (ends && idx + 1 == out.notes.size()) {                          // the phrase's end: a stable degree
            const int pc = ((d % 7) + 7) % 7;
            if (pc == 1) d += (target > static_cast<float>(d) ? 1 : -1);
            else if (pc == 3) d += (target > static_cast<float>(d) ? 1 : -1);
            else if (pc == 5) d -= 1;
            else if (pc == 6) d += 1;
        }
        leap = k > 0 ? d - prev : 0;
        x.degree = static_cast<int16_t>(d);
        x.alter = 0;
        prev = d; prevT = target; ++k;
    }
    return !(out == in);
}

bool phraseRhythm(const Phrase& in, int from, int to, const int32_t* at, const uint8_t* vel, int n, uint32_t seed, Phrase& out) {
    out = in;
    if (!at || n < 1 || to <= from) return false;
    FixedVector<PhraseNote, kPhraseNotes> src;
    int before = 0; bool any = false;
    for (const auto& x : in.notes) {
        if (x.at >= from && x.at < to) src.push_back(x);
        else if (x.at < from) { before = x.degree; any = true; }
    }
    if (src.empty()) { PhraseNote x; x.degree = static_cast<int16_t>(any ? before : (in.notes.empty() ? 0 : in.notes[0].degree)); src.push_back(x); }
    int32_t on[kPhraseNotes]; uint8_t vv[kPhraseNotes]; int k = 0;
    for (int i = 0; i < n && k < kPhraseNotes; ++i) {
        if (at[i] < from || at[i] >= to) continue;
        bool dup = false;
        for (int j = 0; j < k; ++j) if (on[j] == at[i]) { dup = true; vv[j] = std::max(vv[j], vel ? vel[i] : uint8_t{80}); }
        if (!dup) { on[k] = at[i]; vv[k] = vel ? vel[i] : 80; ++k; }
    }
    if (k == 0) return false;
    for (int i = 1; i < k; ++i)                                           // in time order
        for (int j = i; j > 0 && on[j - 1] > on[j]; --j) { std::swap(on[j - 1], on[j]); std::swap(vv[j - 1], vv[j]); }
    Phrase p = in;
    p.notes.clear();
    for (const auto& x : in.notes) if (x.at < from || x.at >= to) p.notes.push_back(x);
    // fewer taps than notes: the weakest go (by where they fell in the bar; the first always stays)
    while (static_cast<int>(src.size()) > k) {
        std::size_t weakest = 1;
        for (std::size_t j = 1; j < src.size(); ++j) {
            const int a = strength(src[j].at, in.bar, in.unit), b = strength(src[weakest].at, in.bar, in.unit);
            if (a < b || (a == b && src[j].len < src[weakest].len)) weakest = j;
        }
        src.erase_at(weakest);
    }
    const int ms = static_cast<int>(src.size());
    int place[kPhraseNotes];                                              // which tap each pitch falls on
    for (int j = 0; j < ms; ++j) place[j] = ms == 1 ? 0 : static_cast<int>(std::lround(static_cast<float>(j) * static_cast<float>(k - 1) / static_cast<float>(ms - 1)));
    int j = 0;
    for (int i = 0; i < k && p.notes.size() < static_cast<std::size_t>(kPhraseNotes); ++i) {
        while (j + 1 < ms && place[j + 1] <= i) ++j;
        PhraseNote x = src[static_cast<std::size_t>(j)];
        if (place[j] != i && j + 1 < ms) {                                 // between two of its pitches: pass or repeat
            const int a = src[static_cast<std::size_t>(j)].degree, b = src[static_cast<std::size_t>(j + 1)].degree;
            const float f = static_cast<float>(i - place[j]) / static_cast<float>(place[j + 1] - place[j]);
            const float d = static_cast<float>(a) + f * static_cast<float>(b - a);
            if (a != b && ((seed >> (i % 16)) & 3) != 0) {
                x.degree = static_cast<int16_t>((seed >> (i % 16)) & 4 ? std::ceil(d) : std::floor(d));
                x.alter = 0;
            }
        }
        x.at = on[i];
        x.len = (i + 1 < k ? on[i + 1] : to) - on[i];
        x.vel = vv[i];
        p.notes.push_back(x);
    }
    for (auto& x : p.notes) if (x.at < from && x.at + x.len > on[0]) x.len = std::max(1, on[0] - x.at);   // what came before ends where they begin
    tidy(p);
    out = p;
    return !(out == in);
}

namespace {
struct Cells { FixedVector<int, kPhraseNotes> first; int n = 0; };   // the first note of each cell
void cellsOf(const Phrase& in, Cells& c) {
    c = Cells{};
    int size = 0;
    for (std::size_t i = 0; i < in.notes.size(); ++i) {
        const int at = in.notes[i].at;
        const bool start = i == 0 || size >= 4 || (size >= 2 && strength(at, in.bar, in.unit) >= 3);
        if (start) { c.first.push_back(static_cast<int>(i)); size = 0; }
        ++size;
    }
    c.n = static_cast<int>(c.first.size());
}
int cellSize(const Phrase& in, const Cells& c, int i) {
    const int e = i + 1 < c.n ? c.first[static_cast<std::size_t>(i + 1)] : static_cast<int>(in.notes.size());
    return e - c.first[static_cast<std::size_t>(i)];
}
int cellStart(const Phrase& in, const Cells& c, int i) { return i == 0 ? 0 : in.notes[static_cast<std::size_t>(c.first[static_cast<std::size_t>(i)])].at; }
int cellEnd(const Phrase& in, const Cells& c, int i) { return i + 1 < c.n ? cellStart(in, c, i + 1) : in.length; }

// How many times each cell sounds, and how many of its notes it keeps, at `level`.
void cellPlan(const Phrase& in, const Cells& c, int level, int* reps, int* keep) {
    for (int i = 0; i < c.n; ++i) { reps[i] = 1; keep[i] = cellSize(in, c, i); }
    if (level > 0) {
        for (int i = 0; i < c.n; ++i) reps[i] = 1 + level / c.n + (i < level % c.n ? 1 : 0);
    } else {
        int k = -level;
        while (k > 0) {
            bool any = false;
            for (int i = c.n - 1; i >= 0 && k > 0; --i) if (keep[i] > 1) { --keep[i]; --k; any = true; }
            if (!any) break;
        }
    }
}
// The cells laid out; false if it would not fit.
bool cellsBuild(const Phrase& in, const Cells& c, int level, Phrase& out) {
    std::array<int, kPhraseNotes> reps{}, keep{};
    cellPlan(in, c, level, reps.data(), keep.data());
    out = in;
    out.notes.clear();
    int cursor = 0;
    for (int i = 0; i < c.n; ++i) {
        const int s = cellStart(in, c, i), f = c.first[static_cast<std::size_t>(i)];
        const int e = keep[i] < cellSize(in, c, i) ? in.notes[static_cast<std::size_t>(f + keep[i])].at : cellEnd(in, c, i);
        const int span = std::max(kPhrase16, e - s);
        for (int r = 0; r < reps[i]; ++r) {
            for (int j = 0; j < keep[i]; ++j) {
                if (out.notes.size() >= kPhraseNotes) return false;
                PhraseNote x = in.notes[static_cast<std::size_t>(f + j)];
                x.at = x.at - s + cursor;
                x.len = std::min(x.len, cursor + span - x.at);
                out.notes.push_back(x);
            }
            cursor += span;
            if (cursor > kMaxSteps * kPhrase16) return false;
        }
    }
    out.length = cursor;
    tidy(out);
    return true;
}
} // namespace

PhraseRange phraseCellsRange(const Phrase& in) {
    PhraseRange r;
    if (in.notes.empty()) return r;
    Cells c; cellsOf(in, c);
    for (int i = 0; i < c.n; ++i) r.lo -= cellSize(in, c, i) - 1;
    Phrase tmp;
    while (r.hi < 3 * c.n && cellsBuild(in, c, r.hi + 1, tmp)) ++r.hi;    // at most four times each
    return r;
}
bool phraseCells(const Phrase& in, int level, Phrase& out) {
    const PhraseRange r = phraseCellsRange(in);
    if (level < r.lo || level > r.hi) { out = in; return false; }
    Cells c; cellsOf(in, c);
    if (c.n == 0) { out = in; return level == 0; }
    return cellsBuild(in, c, level, out);
}
int phraseCellsShape(const Phrase& in, int level, uint8_t* out, int max) {
    Cells c; cellsOf(in, c);
    std::array<int, kPhraseNotes> reps{}, keep{};
    cellPlan(in, c, level, reps.data(), keep.data());
    for (int i = 0; i < c.n && i < max; ++i) out[i] = static_cast<uint8_t>(level >= 0 ? reps[i] : keep[i]);
    return c.n;
}

void phraseBuild(const Phrase& in, int count, uint32_t seed, Phrase& out) {
    out = in;
    const int n = static_cast<int>(in.notes.size());
    count = clampi(count, 0, n);
    if (count >= n) return;
    out.notes.clear();
    Rng r(seed, 0xB01D);
    std::array<bool, kPhraseNotes> in_{};
    std::array<int, kPhraseNotes> noise{};
    for (int i = 0; i < n; ++i) noise[static_cast<std::size_t>(i)] = static_cast<int>(r.below(seed == 0 ? 1 : 16));
    for (int k = 0; k < count; ++k) {
        int best = -1, bestScore = -1;
        for (int i = 0; i < n; ++i) {
            if (in_[static_cast<std::size_t>(i)]) continue;
            const int at = in.notes[static_cast<std::size_t>(i)].at;
            int near = 0;
            for (int j = 0; j < n && k > 0; ++j) {
                if (!in_[static_cast<std::size_t>(j)]) continue;
                int d = std::abs(in.notes[static_cast<std::size_t>(j)].at - at);
                d = std::min(d, in.length - d);
                if (d <= 2 * kPhrase16) near = 1;
            }
            const int score = (k == 0 ? (at == 0 ? 100 : 0) : near * 14) + strength(at, in.bar, in.unit) * 6 + noise[static_cast<std::size_t>(i)];
            if (score > bestScore) { bestScore = score; best = i; }
        }
        in_[static_cast<std::size_t>(best)] = true;
    }
    for (int i = 0; i < n; ++i) if (in_[static_cast<std::size_t>(i)]) out.notes.push_back(in.notes[static_cast<std::size_t>(i)]);
}

bool phraseFromPattern(const Pattern& p, int barTicks, Phrase& out) {
    const int S = kPhraseStepTicks;
    out = Phrase{};
    out.bar = clampi(barTicks, 2 * kPhraseTPQ, 8 * kPhraseTPQ);
    const int n = clampi(p.rhythm.length, 1, kMaxSteps);
    out.length = n * S;
    int pi = 0;
    for (int i = 0; i < n && !out.notes.full(); ++i) {
        if (p.rhythm.at(i).type != RhythmStep::Type::Trigger) continue;
        const PitchStep& s = p.pitch.at(p.pitch.length ? pi % p.pitch.length : 0);
        ++pi;
        if (s.notes.empty()) continue;
        const PitchRef& r = s.notes[0];
        if (r.kind != PitchRef::Kind::ScaleDegree) continue;
        PhraseNote x;
        const int sn = p.authored.scale.n;
        if (sn == 7 || sn == 0) x.degree = static_cast<int16_t>(r.degree + 7 * r.octave);
        else {                                         // played in a scale of another size: its note in seven degrees
            HarmonicContext f = p.authored;
            f.scale = phraseFrame(p.authored.scale);
            PitchRef at = r; at.alteration = 0;
            const int m = nearestScalePitch(realizeIn(at, p.authored, 60), f, 0);
            const int d = degreeOfPitch(m, f, 60);
            x.degree = static_cast<int16_t>(d == INT16_MIN ? r.degree : d);
        }
        x.alter = r.alteration;
        x.at = i * S;
        int len = 1;
        while (i + len < n && p.rhythm.at(i + len).type == RhythmStep::Type::Tie) ++len;
        x.len = len * S;
        const int vi = p.velocity.length ? i % p.velocity.length : 0, ai = p.artic.length ? i % p.artic.length : 0;
        x.vel = p.velocity.at(vi).value;
        x.gate = p.artic.at(ai).gatePermille;
        out.notes.push_back(x);
    }
    return !out.notes.empty();
}

} // namespace genseq
