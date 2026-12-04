// genseq — portable utilities: fixed-capacity containers, integer math, hashing.
// No heap allocation, no exceptions.
#pragma once
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace genseq {

// ---------------------------------------------------------------------------
// FixedVector: std::vector-like container with compile-time capacity.
// Overflowing push_back is ignored and reported (returns false); never allocates.
template <typename T, std::size_t N>
class FixedVector {
public:
    static_assert(std::is_trivially_destructible_v<T> || true);
    constexpr FixedVector() = default;
    constexpr FixedVector(std::initializer_list<T> il) {
        for (const auto& v : il) push_back(v);
    }
    constexpr bool push_back(const T& v) {
        if (size_ >= N) return false;
        data_[size_++] = v;
        return true;
    }
    constexpr void pop_back() { if (size_) --size_; }
    constexpr void clear() { size_ = 0; }
    constexpr void resize(std::size_t n, const T& fill = T{}) {
        if (n > N) n = N;
        for (std::size_t i = size_; i < n; ++i) data_[i] = fill;
        size_ = n;
    }
    constexpr void erase_at(std::size_t i) {
        if (i >= size_) return;
        for (std::size_t j = i + 1; j < size_; ++j) data_[j - 1] = data_[j];
        --size_;
    }
    constexpr std::size_t size() const { return size_; }
    static constexpr std::size_t capacity() { return N; }
    constexpr bool empty() const { return size_ == 0; }
    constexpr bool full() const { return size_ == N; }
    constexpr T& operator[](std::size_t i) { assert(i < size_); return data_[i]; }
    constexpr const T& operator[](std::size_t i) const { assert(i < size_); return data_[i]; }
    constexpr T& back() { return data_[size_ - 1]; }
    constexpr const T& back() const { return data_[size_ - 1]; }
    constexpr T* begin() { return data_.data(); }
    constexpr T* end() { return data_.data() + size_; }
    constexpr const T* begin() const { return data_.data(); }
    constexpr const T* end() const { return data_.data() + size_; }
    constexpr std::span<T> span() { return {data_.data(), size_}; }
    constexpr std::span<const T> span() const { return {data_.data(), size_}; }
    friend constexpr bool operator==(const FixedVector& a, const FixedVector& b) {
        if (a.size_ != b.size_) return false;
        for (std::size_t i = 0; i < a.size_; ++i)
            if (!(a.data_[i] == b.data_[i])) return false;
        return true;
    }

private:
    std::array<T, N> data_{};
    std::size_t size_ = 0;
};

// ---------------------------------------------------------------------------
// RingBuffer: fixed capacity, overwrites oldest when full.
template <typename T, std::size_t N>
class RingBuffer {
public:
    void push(const T& v) {
        data_[(head_ + size_) % N] = v;
        if (size_ < N) ++size_; else head_ = (head_ + 1) % N;
    }
    bool pop_back(T& out) {
        if (!size_) return false;
        --size_;
        out = data_[(head_ + size_) % N];
        return true;
    }
    std::size_t size() const { return size_; }
    const T& operator[](std::size_t i) const { return data_[(head_ + i) % N]; } // 0 = oldest
    T& operator[](std::size_t i) { return data_[(head_ + i) % N]; }
    void clear() { head_ = size_ = 0; }

private:
    std::array<T, N> data_{};
    std::size_t head_ = 0, size_ = 0;
};

// ---------------------------------------------------------------------------
// Integer math. All musical decisions use integers (see ARCHITECTURE §4.3).
// 128-bit intermediates (GCC/Clang extension, also available on ARM embedded GCC).
__extension__ typedef __int128 i128;
__extension__ typedef unsigned __int128 u128;

constexpr int64_t floorDiv(i128 a, i128 b) {
    i128 q = a / b, r = a % b;
    if ((r != 0) && ((r < 0) != (b < 0))) --q;
    return static_cast<int64_t>(q);
}
constexpr int64_t ceilDiv(i128 a, i128 b) { return -floorDiv(-a, b); }
constexpr int floorMod(int a, int b) { int m = a % b; return m < 0 ? m + b : m; }
constexpr int floorDivInt(int a, int b) { return static_cast<int>(floorDiv(a, b)); }

template <typename T> constexpr T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

// FNV-1a 64-bit — used for stable identities (voice ids, RNG stream ids).
constexpr uint64_t fnv1a64(std::string_view s, uint64_t h = 1469598103934665603ull) {
    for (char c : s) { h ^= static_cast<uint8_t>(c); h *= 1099511628211ull; }
    return h;
}
constexpr uint64_t hashCombine(uint64_t a, uint64_t b) {
    // splitmix-style finaliser of a mixed with b
    uint64_t z = a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2));
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

} // namespace genseq
