#pragma once
// Tiny dependency-free test harness. Swap for Catch2/GoogleTest once we add a
// package manager (vcpkg) in the Phase 0 spikes.
#include <cmath>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace rcdtest {

struct Case {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int n = 0;
    return n;
}

struct Registrar {
    Registrar(std::string name, std::function<void()> fn) { registry().push_back({std::move(name), std::move(fn)}); }
};

inline void fail(const char* file, int line, const std::string& msg) {
    ++failures();
    std::cerr << file << ":" << line << ": FAILED: " << msg << "\n";
}

}  // namespace rcdtest

#define RCD_CAT2(a, b) a##b
#define RCD_CAT(a, b) RCD_CAT2(a, b)
#define TEST_CASE(name)                                                               \
    static void RCD_CAT(rcd_test_fn_, __LINE__)();                                    \
    static rcdtest::Registrar RCD_CAT(rcd_test_reg_, __LINE__)(name, &RCD_CAT(rcd_test_fn_, __LINE__)); \
    static void RCD_CAT(rcd_test_fn_, __LINE__)()

#define CHECK(expr) \
    do { if (!(expr)) rcdtest::fail(__FILE__, __LINE__, #expr); } while (0)

#define CHECK_NEAR(a, b, tol)                                                                        \
    do {                                                                                             \
        const double va_ = (a), vb_ = (b);                                                           \
        if (std::abs(va_ - vb_) > (tol))                                                             \
            rcdtest::fail(__FILE__, __LINE__, #a " = " + std::to_string(va_) + ", expected " + std::to_string(vb_)); \
    } while (0)

#define CHECK_THROWS(expr)                                                  \
    do {                                                                    \
        bool threw_ = false;                                                \
        try { (void)(expr); } catch (...) { threw_ = true; }                \
        if (!threw_) rcdtest::fail(__FILE__, __LINE__, "expected throw: " #expr); \
    } while (0)
