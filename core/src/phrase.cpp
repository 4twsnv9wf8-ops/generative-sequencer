// genseq — phrases (see phrase.hpp).
#include "genseq/phrase.hpp"

#include <algorithm>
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
int strength(int at, int bar) {
    if (at % bar == 0) return 5;
    if (bar % 8 == 0 && at % (bar / 2) == 0) return 4;
    if (at % 4 == 0) return 3;
    if (at % 2 == 0) return 2;
    return 1;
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

int velocity(const Style& s, int at, int bar, bool accents, Rng& r) {
    int v = s.vel + r.range(-s.spread, s.spread);
    const int st = strength(at, bar);
    if (st >= 4) v += 6;
    else if (st <= 1) v -= 4;
    if (accents && st >= 3) v += 10;
    return clampi(v, 30, 124);
}

void push(Notes& out, int degree, int at, int len, int vel, int gate) {
    if (out.full() || len <= 0) return;
    PhraseNote n;
    n.degree = static_cast<int16_t>(degree);
    n.at = static_cast<uint8_t>(at);
    n.len = static_cast<uint8_t>(len);
    n.vel = static_cast<uint8_t>(vel);
    n.gate = static_cast<uint16_t>(gate);
    out.push_back(n);
}

int nearestTonic(int d) { const int o = (d >= 0 ? d + 3 : d - 3) / 7; return o * 7; }   // 0, ±7 … whichever is nearer

// --- the three kinds of material -------------------------------------------------------------------
void motif(PhraseCharacter ch, int T, int bar, Rng& shape, Rng& surf, Notes& out) {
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
            push(out, p[i], at, c[i].len, velocity(st, at, bar, ch == PhraseCharacter::Driving, surf), st.gate);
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

void bass(PhraseCharacter ch, int T, int bar, Rng& shape, Rng& surf, Notes& out) {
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
            push(out, d, at, c[i].len, velocity(st, at, bar, ch == PhraseCharacter::Driving, surf), st.gate);
        }
    }
}

int totalOf(int bars, int bar) { return clampi(bars, 1, 8) * bar; }

void sortNotes(Notes& n) {
    std::sort(&n[0], &n[0] + n.size(), [](const PhraseNote& a, const PhraseNote& b) { return a.at < b.at; });
}

// Each note sounds at most until the next onset or the phrase's end.
void tidy(Phrase& p) {
    if (p.notes.empty()) return;
    sortNotes(p.notes);
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const int end = i + 1 < p.notes.size() ? p.notes[i + 1].at : p.steps;
        p.notes[i].len = static_cast<uint8_t>(clampi(p.notes[i].len, 1, std::max(1, end - p.notes[i].at)));
    }
}

} // namespace

void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, uint32_t shapeSeed, uint32_t surfaceSeed, Phrase& out) {
    out = Phrase{};
    out.kind = kind; out.character = ch;
    out.bar = static_cast<uint8_t>(clampi(beatsPerBar, 2, 8) * 4);
    while (bars > 1 && bars * out.bar > kPhraseMaxSteps) --bars;
    const int T = totalOf(bars, out.bar);
    out.steps = static_cast<uint8_t>(std::min(T, kPhraseMaxSteps));
    out.shape = shapeSeed; out.surface = surfaceSeed;
    Rng shape(shapeSeed, streamId(static_cast<uint64_t>(kind) * 16 + static_cast<uint64_t>(ch), "phrase/shape"));
    Rng surf(surfaceSeed, streamId(shapeSeed, "phrase/surface"));
    switch (kind) {
        case PhraseKind::Ostinato: ostinato(ch, out.steps, out.bar, shape, surf, out.notes); break;
        case PhraseKind::Bass: bass(ch, out.steps, out.bar, shape, surf, out.notes); break;
        default: motif(ch, out.steps, out.bar, shape, surf, out.notes); break;
    }
    tidy(out);
}

void phraseMore(const Phrase& in, uint32_t surface, Phrase& out) {
    const int bar = std::max<int>(8, in.bar);
    phraseGenerate(in.kind, in.character, std::max(1, in.steps / bar), bar / 4, in.shape, surface, out);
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
    const int N = static_cast<int>(n.size()), T = p.steps;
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
            for (int i = 0; i + 1 < N; ++i) if (n[static_cast<std::size_t>(i)].len >= 4) c.push_back(i);
            if (c.empty() || n.full()) return false;
            const int i = c[r.below(c.size())];
            PhraseNote a = n[static_cast<std::size_t>(i)], b = a;
            const int half = a.len / 2;
            a.len = static_cast<uint8_t>(half);
            b.at = static_cast<uint8_t>(a.at + half);
            b.len = static_cast<uint8_t>(n[static_cast<std::size_t>(i)].len - half);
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
            const int q = std::max(2, T / 4);
            Notes head, keep;
            for (const auto& x : n) { if (x.at < q) head.push_back(x); if (x.at < T - q) keep.push_back(x); }
            if (head.empty() || head.size() == static_cast<std::size_t>(N)) return false;
            const int shift = r.chance(probFromPermille(500)) ? 0 : -1;
            for (auto x : head) { x.at = static_cast<uint8_t>(x.at + T - q); x.degree = static_cast<int16_t>(x.degree + shift); keep.push_back(x); }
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
                a.len = static_cast<uint8_t>(b.at + b.len - a.at);
                n.erase_at(static_cast<std::size_t>(i + 1));
                return true;
            }
            for (int k = 0; k < N; ++k) {
                const int i = static_cast<int>((r.below(static_cast<uint64_t>(N)) + static_cast<uint64_t>(k)) % static_cast<uint64_t>(N));
                auto& a = n[static_cast<std::size_t>(i)];
                if (a.len < 2 || n.full()) continue;
                PhraseNote b = a;
                const int half = a.len / 2;
                a.len = static_cast<uint8_t>(half);
                b.at = static_cast<uint8_t>(a.at + half);
                b.len = static_cast<uint8_t>(b.len - half);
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
        c.push_back({i, strength(x.at, out.bar) * 16 + x.len});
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
            if (!kept.empty()) kept[kept.size() - 1].len = static_cast<uint8_t>(x.at + x.len - kept[kept.size() - 1].at);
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
    const int T = in.steps;
    const bool grow = 2 * T <= kPhraseMaxSteps && 2 * in.notes.size() <= static_cast<std::size_t>(kPhraseNotes);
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
        x.at = static_cast<uint8_t>(x.at + half);
        if (q[i].at >= half / 2) x.degree = static_cast<int16_t>(x.degree - 1);
        a.push_back(x);
    }
    auto& al = a[a.size() - 1];
    al.degree = static_cast<int16_t>(nearestTonic(q[q.size() - 1].degree));
    al.len = static_cast<uint8_t>(std::max<int>(al.len, std::min(4, 2 * half - al.at)));
    if (a.size() >= 2) {
        auto& ap = a[a.size() - 2];
        if (std::abs(ap.degree - al.degree) > 2) ap.degree = static_cast<int16_t>(al.degree + (ap.degree > al.degree ? 1 : -1));
    }
    out.notes = q;
    for (const auto& x : a) out.notes.push_back(x);
    out.steps = static_cast<uint8_t>(2 * half);
    tidy(out);
}

void phraseToPattern(const Phrase& ph, Pattern& p) {
    const int n = clampi(ph.steps, 1, kMaxSteps);
    p = Pattern{};
    p.pitch.length = 0;
    p.pitch.advance = AdvanceMode::PerTrigger;
    p.rhythm.length = p.velocity.length = p.artic.length = static_cast<uint16_t>(n);
    p.velocity.advance = p.artic.advance = AdvanceMode::PerStep;
    p.prob.length = 1; p.prob.at(0).threshold = kProbOne;
    for (int i = 0; i < n; ++i) { p.rhythm.at(i) = {RhythmStep::Type::Rest, 1, 1}; p.velocity.at(i) = {72, false}; p.artic.at(i).gatePermille = 900; }
    for (const auto& x : ph.notes) {
        if (x.at >= n || p.pitch.length >= kMaxSteps) continue;
        PitchRef r; r.degree = x.degree; r.alteration = x.alter;
        PitchStep s; s.notes.push_back(r);
        p.pitch.steps[p.pitch.length++] = s;
        p.rhythm.at(x.at) = {RhythmStep::Type::Trigger, 1, 1};
        p.velocity.at(x.at) = {x.vel, x.vel >= 100};
        for (int j = x.at + 1; j < std::min(n, x.at + x.len); ++j) p.rhythm.at(j).type = RhythmStep::Type::Tie;
        p.artic.at(x.at).gatePermille = static_cast<uint16_t>(clampi(x.gate, 20, 1000));
    }
    if (p.pitch.length == 0) { p.pitch.length = 1; }
}

bool phraseFromPattern(const Pattern& p, int bar, Phrase& out) {
    out = Phrase{};
    out.bar = static_cast<uint8_t>(clampi(bar, 8, 32));
    const int n = clampi(p.rhythm.length, 1, kMaxSteps);
    out.steps = static_cast<uint8_t>(n);
    int pi = 0;
    for (int i = 0; i < n && !out.notes.full(); ++i) {
        if (p.rhythm.at(i).type != RhythmStep::Type::Trigger) continue;
        const PitchStep& s = p.pitch.at(p.pitch.length ? pi % p.pitch.length : 0);
        ++pi;
        if (s.notes.empty()) continue;
        const PitchRef& r = s.notes[0];
        if (r.kind != PitchRef::Kind::ScaleDegree) continue;
        PhraseNote x;
        x.degree = static_cast<int16_t>(r.degree + 7 * r.octave);
        x.alter = r.alteration;
        x.at = static_cast<uint8_t>(i);
        int len = 1;
        while (i + len < n && p.rhythm.at(i + len).type == RhythmStep::Type::Tie) ++len;
        x.len = static_cast<uint8_t>(len);
        const int vi = p.velocity.length ? i % p.velocity.length : 0, ai = p.artic.length ? i % p.artic.length : 0;
        x.vel = p.velocity.at(vi).value;
        x.gate = p.artic.at(ai).gatePermille;
        out.notes.push_back(x);
    }
    return !out.notes.empty();
}

} // namespace genseq
