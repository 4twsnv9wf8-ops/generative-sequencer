// genseq — motif memory and development. See motif.hpp and docs/SATIE.md.
#include "genseq/motif.hpp"
#include <algorithm>

namespace genseq {

namespace {
constexpr const char* kOps[] = {"repetition", "transposition", "augmentation", "diminution", "extension", "fragmentation", "ornamentation", "inversion", "modal", "reharmonization"};
int sgn(int x) { return (x > 0) - (x < 0); }
int firstNote(const MotifSeq& m) { for (std::size_t i = 0; i < m.size(); ++i) if (!m[i].rest) return static_cast<int>(i); return -1; }
} // namespace

const char* toString(MotifOp op) { return kOps[static_cast<int>(op)]; }
bool parseMotifOp(std::string_view s, MotifOp& out) {
    for (int i = 0; i < kMotifOps; ++i) if (s == kOps[i]) { out = static_cast<MotifOp>(i); return true; }
    return false;
}

int motifNotes(const MotifSeq& m) { int n = 0; for (const auto& x : m) n += !x.rest; return n; }
int motifSteps(const MotifSeq& m) { int n = 0; for (const auto& x : m) n += x.dur; return n; }

bool developMotif(const MotifSeq& in, MotifOp op, Rng& rng, int transposeMax, MotifSeq& out) {
    out = in;
    const int notes = motifNotes(in);
    if (notes == 0) return false;
    switch (op) {
        case MotifOp::Repeat: return true;
        case MotifOp::Transpose: {
            if (transposeMax < 1) return false;
            const int k = rng.range(1, transposeMax) * (rng.below(2) ? 1 : -1);
            for (auto& x : out) if (!x.rest) x.degree = static_cast<int16_t>(x.degree + k);
            return true;
        }
        case MotifOp::Augment:
            for (const auto& x : in) if (x.dur * 2 > kMaxMotifDur) return false;
            for (auto& x : out) x.dur = static_cast<uint16_t>(x.dur * 2);
            return true;
        case MotifOp::Diminish: {
            bool any = false;
            for (auto& x : out) if (x.dur >= 2) { x.dur = static_cast<uint16_t>(x.dur / 2); any = true; }
            if (!any) out = in;
            return any;
        }
        case MotifOp::Extend: {
            // Sequence the motif's last two notes a step further in the direction it travels.
            if (notes < 2) return false;
            int a = -1, b = -1;
            for (int i = static_cast<int>(in.size()) - 1; i >= 0 && a < 0; --i) if (!in[static_cast<std::size_t>(i)].rest) { if (b < 0) b = i; else a = i; }
            const int f = firstNote(in);
            int shift = sgn(in[static_cast<std::size_t>(b)].degree - in[static_cast<std::size_t>(f)].degree);
            if (shift == 0) shift = -1;
            if (out.size() + 2 > static_cast<std::size_t>(kMaxMotif)) return false;
            for (int i : {a, b}) {
                MotifNote x = in[static_cast<std::size_t>(i)];
                x.degree = static_cast<int16_t>(x.degree + shift);
                out.push_back(x);
            }
            return true;
        }
        case MotifOp::Fragment: {
            // The head or the tail: about half the motif, at least two notes.
            if (notes < 3) return false;
            const int n = static_cast<int>(in.size()), keep = (n + 1) / 2;
            const bool tail = rng.below(2) == 1;
            out.clear();
            for (int i = tail ? n - keep : 0; i < (tail ? n : keep); ++i) out.push_back(in[static_cast<std::size_t>(i)]);
            if (motifNotes(out) < 2) { out = in; return false; }
            return true;
        }
        case MotifOp::Ornament: {
            // A written passing note between two notes a third apart, else a written appoggiatura
            // from above. Each takes half of a note of two steps or more.
            if (out.full()) return false;
            FixedVector<int8_t, kMaxMotif> pass, app;
            for (std::size_t i = 0; i < in.size(); ++i) {
                if (in[i].rest || in[i].dur < 2) continue;
                if (i + 1 < in.size() && !in[i + 1].rest && std::abs(in[i + 1].degree - in[i].degree) == 2) pass.push_back(static_cast<int8_t>(i));
                else app.push_back(static_cast<int8_t>(i));
            }
            const bool usePass = !pass.empty();
            const auto& set = usePass ? pass : app;
            if (set.empty()) return false;
            const std::size_t i = static_cast<std::size_t>(set[static_cast<std::size_t>(rng.below(set.size()))]);
            const MotifNote n = in[i];
            const uint16_t half = static_cast<uint16_t>(n.dur / 2);
            out.clear();
            for (std::size_t k = 0; k < in.size(); ++k) {
                if (k != i) { out.push_back(in[k]); continue; }
                if (usePass) {
                    out.push_back({n.degree, static_cast<uint16_t>(n.dur - half), false});
                    out.push_back({static_cast<int16_t>(n.degree + sgn(in[i + 1].degree - n.degree)), half, false});
                } else {
                    out.push_back({static_cast<int16_t>(n.degree + 1), half, false});
                    out.push_back({n.degree, static_cast<uint16_t>(n.dur - half), false});
                }
            }
            return true;
        }
        case MotifOp::Invert: {
            const int16_t axis = in[static_cast<std::size_t>(firstNote(in))].degree;
            for (auto& x : out) if (!x.rest) x.degree = static_cast<int16_t>(2 * axis - x.degree);
            return true;
        }
        case MotifOp::Modal:
        case MotifOp::Reharmonize: return false;          // not a change of the line: chosen where the phrase is built
        case MotifOp::Count: break;
    }
    return false;
}

void generateMotif(int n, const FixedVector<uint16_t, 16>& durations, int finalSteps, Rng& rng, MotifSeq& out) {
    out.clear();
    n = std::clamp(n, 1, kMaxMotif);
    static constexpr int16_t kStart[] = {0, 2, 4};
    static constexpr int kMove[] = {-3, -2, -1, 1, 2, 3};
    static constexpr uint32_t kMoveW[] = {1, 2, 4, 4, 2, 1};
    static constexpr uint16_t kDur[] = {1, 2, 2, 3};
    int16_t d = kStart[rng.below(3)];
    for (int i = 0; i < n; ++i) {
        if (i > 0) d = static_cast<int16_t>(d + kMove[rng.weighted(std::span<const uint32_t>(kMoveW, 6))]);
        const uint16_t dur = durations.empty() ? kDur[rng.below(4)] : std::max<uint16_t>(1, durations[static_cast<std::size_t>(i) % durations.size()]);
        out.push_back({d, dur, false});
    }
    if (finalSteps > 0 && !out.empty()) out[out.size() - 1].dur = static_cast<uint16_t>(std::max<int>(out[out.size() - 1].dur, std::min(finalSteps, kMaxMotifDur)));
}

} // namespace genseq
