// genseq — counter-based deterministic randomness (ARCHITECTURE §4).
//
// value = mix(key + counter·φ), key = mix(sceneSeed ⊕ streamId).
// A stream is fully described by (key, counter): exact continuation needs only
// the counter, and streams never consume from one another.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include "genseq/util.hpp"

namespace genseq {

constexpr uint64_t mix64(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// Probability as a 32-bit threshold: p = threshold / 2^32.
using Prob = uint32_t;
constexpr Prob kProbOne = 0xFFFFFFFFu;
constexpr Prob probFromPermille(int permille) {
    if (permille <= 0) return 0;
    if (permille >= 1000) return kProbOne;
    return static_cast<Prob>((static_cast<uint64_t>(permille) << 32) / 1000);
}

// Stable stream identity from a path, e.g. streamId(voiceUuid, "pitch/mutate").
constexpr uint64_t streamId(uint64_t owner, std::string_view purpose) {
    return hashCombine(owner, fnv1a64(purpose));
}

class Rng {
public:
    Rng() = default;
    Rng(uint64_t sceneSeed, uint64_t stream) : key_(mix64(sceneSeed ^ mix64(stream))) {}

    uint64_t next() { return mix64(key_ + (counter_++) * 0x9e3779b97f4a7c15ull); }
    // Uniform integer in [0, n). Multiply-high mapping (deterministic, tiny bias < n/2^64).
    uint64_t below(uint64_t n) {
        if (n <= 1) { next(); return 0; }
        return static_cast<uint64_t>((static_cast<u128>(next()) * n) >> 64);
    }
    int range(int lo, int hiInclusive) { return lo + static_cast<int>(below(static_cast<uint64_t>(hiInclusive - lo + 1))); }
    bool chance(Prob p) {
        uint32_t r = static_cast<uint32_t>(next() >> 32);
        return p == kProbOne ? true : r < p;
    }
    // Index chosen proportionally to integer weights. Returns -1 if all zero
    // (still consumes one draw so stream position is independent of weights).
    int weighted(std::span<const uint32_t> w) {
        uint64_t total = 0;
        for (auto x : w) total += x;
        uint64_t r = below(total ? total : 1);
        if (!total) return -1;
        for (std::size_t i = 0; i < w.size(); ++i) {
            if (r < w[i]) return static_cast<int>(i);
            r -= w[i];
        }
        return static_cast<int>(w.size()) - 1;
    }

    uint64_t counter() const { return counter_; }
    void setCounter(uint64_t c) { counter_ = c; }
    uint64_t key() const { return key_; }

private:
    uint64_t key_ = 0;
    uint64_t counter_ = 0;
};

} // namespace genseq
