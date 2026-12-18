// Minimal in-house test harness. Upstream uses Rust's built-in test
// framework; Fluido needs no external dependency for assertions, so this is
// the whole of it: registrations, a filterable runner and a nonzero exit
// code on failure.

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace fluido::test {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& cases() {
    static std::vector<Case> registry;
    return registry;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { cases().push_back(Case{name, fn}); }
};

inline int run_all(int argc, char** argv, const char* filter) {
    (void)argc;
    (void)argv;
    int ran = 0;
    for (const Case& c : cases()) {
        if (filter && std::string(c.name).find(filter) == std::string::npos) {
            continue;
        }
        ++ran;
        std::printf("[ RUN  ] %s\n", c.name);
        const int before = failures();
        c.fn();
        if (failures() == before) {
            std::printf("[  OK  ] %s\n", c.name);
        }
    }
    std::printf("%d test(s) run, %d failure(s)\n", ran, failures());
    return failures() == 0 ? 0 : 1;
}

}  // namespace fluido::test

#define FLUIDO_TEST(suite, name)                                                     \
    static void fluido_test_##suite##_##name();                                      \
    static ::fluido::test::Registrar fluido_reg_##suite##_##name(                    \
        #suite "::" #name, &fluido_test_##suite##_##name);                           \
    static void fluido_test_##suite##_##name()

#define FLUIDO_EXPECT(cond)                                                          \
    do {                                                                             \
        if (!(cond)) {                                                               \
            ++::fluido::test::failures();                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                            \
    } while (false)

#define FLUIDO_EXPECT_EQ(a, b)                                                       \
    do {                                                                             \
        const auto& va_ = (a);                                                       \
        const auto& vb_ = (b);                                                       \
        if (!(va_ == vb_)) {                                                         \
            ++::fluido::test::failures();                                            \
            std::printf("  FAILED %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b);   \
        }                                                                            \
    } while (false)

#define FLUIDO_EXPECT_NEAR(a, b, eps)                                                \
    do {                                                                             \
        const double va_ = static_cast<double>(a);                                   \
        const double vb_ = static_cast<double>(b);                                   \
        if (!(std::abs(va_ - vb_) <= static_cast<double>(eps))) {                    \
            ++::fluido::test::failures();                                            \
            std::printf(                                                             \
                "  FAILED %s:%d: |%s - %s| = %g > %g\n",                             \
                __FILE__,                                                             \
                __LINE__,                                                             \
                #a,                                                                   \
                #b,                                                                   \
                std::abs(va_ - vb_),                                                  \
                static_cast<double>(eps));                                            \
        }                                                                            \
    } while (false)
