#include "genseq/markov.hpp"

namespace genseq {

const MarkovRow* MarkovTable::find(uint16_t ctx) const {
    for (const auto& r : rows) if (r.ctx == ctx) return &r;
    return nullptr;
}

void MarkovTable::add(uint16_t ctx, int next) {
    if (next < 0 || next >= kMarkovStates) return;
    MarkovRow* row = nullptr;
    for (auto& r : rows) if (r.ctx == ctx) { row = &r; break; }
    if (!row) {
        if (rows.full()) return;
        MarkovRow nr; nr.ctx = ctx;
        rows.push_back(nr);
        row = &rows[rows.size() - 1];
    }
    auto& c = row->n[static_cast<std::size_t>(next)];
    if (c == UINT16_MAX) {                 // halve the row: old material fades, proportions stay
        row->total = 0;
        for (auto& x : row->n) { x = static_cast<uint16_t>(x / 2); row->total += x; }
    }
    ++c; ++row->total;
}

uint32_t MarkovTable::observations() const {
    for (const auto& r : rows) if (r.ctx == 0) return r.total;
    return 0;
}

void MarkovModel::learn(MarkovHist& h, bool rest, int degree, int steps) {
    const int rs = markovRhythmState(rest, steps);
    rhythm.add(0, rs);
    if (h.r2 >= 0) rhythm.add(markovCtx1(h.r2), rs);
    if (h.r1 >= 0 && h.r2 >= 0) rhythm.add(markovCtx2(h.r1, h.r2), rs);
    h.r1 = h.r2; h.r2 = static_cast<int8_t>(rs);
    if (!rest) {
        const int ps = markovPitchState(degree);
        pitch.add(0, ps);
        if (h.p2 >= 0) pitch.add(markovCtx1(h.p2), ps);
        if (h.p1 >= 0 && h.p2 >= 0) pitch.add(markovCtx2(h.p1, h.p2), ps);
        h.p1 = h.p2; h.p2 = static_cast<int8_t>(ps);
    }
    ++learned;
}

int markovDraw(const MarkovTable& t, int order, int a, int b, Rng& r, int* usedOrder) {
    const MarkovRow* row = nullptr;
    int used = -1;
    if (order >= 2 && a >= 0 && b >= 0) { row = t.find(markovCtx2(a, b)); used = 2; }
    if ((!row || !row->total) && b >= 0) { row = t.find(markovCtx1(b)); used = 1; }
    if (!row || !row->total) { row = t.find(0); used = 0; }
    std::array<uint32_t, kMarkovStates> w{};
    if (row && row->total) for (int i = 0; i < kMarkovStates; ++i) w[static_cast<std::size_t>(i)] = row->n[static_cast<std::size_t>(i)];
    const int k = r.weighted(w);
    if (usedOrder) *usedOrder = k < 0 ? -1 : used;
    return k;
}

} // namespace genseq
