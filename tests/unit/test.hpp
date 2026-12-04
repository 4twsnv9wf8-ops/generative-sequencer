// Minimal self-contained test harness (no external dependencies).
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace t {
struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int c = 0; return c; }
struct Reg { Reg(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); } };
}

#define T_CAT2(a, b) a##b
#define T_CAT(a, b) T_CAT2(a, b)
#define TEST_CASE(name) \
    static void T_CAT(test_fn_, __LINE__)(); \
    static t::Reg T_CAT(test_reg_, __LINE__)(name, T_CAT(test_fn_, __LINE__)); \
    static void T_CAT(test_fn_, __LINE__)()

#define CHECK(cond) do { ++t::checks(); if (!(cond)) { ++t::failures(); \
    std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { ++t::checks(); auto _va = (a); auto _vb = (b); if (!(_va == _vb)) { ++t::failures(); \
    std::printf("  FAIL %s:%d: %s == %s  (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, (long long)_va, (long long)_vb); } } while (0)
#define REQUIRE(cond) do { ++t::checks(); if (!(cond)) { ++t::failures(); \
    std::printf("  FAIL %s:%d: %s (aborting case)\n", __FILE__, __LINE__, #cond); return; } } while (0)
