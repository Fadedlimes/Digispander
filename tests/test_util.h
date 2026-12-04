#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace test {

using Fn = std::function<void()>;

inline std::vector<std::pair<std::string, Fn>>& tests() {
    static std::vector<std::pair<std::string, Fn>> t;
    return t;
}

inline int& failures() {
    static int f = 0;
    return f;
}

struct Reg {
    Reg(const char* name, Fn fn) { tests().emplace_back(name, fn); }
};

}  // namespace test

#define TEST(name)                    \
    static void name();               \
    static ::test::Reg reg_##name(#name, name); \
    static void name()

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++::test::failures();                                         \
        }                                                                 \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                             \
    do {                                                                  \
        const double _a = (a);                                            \
        const double _b = (b);                                            \
        if (std::fabs(_a - _b) > (eps)) {                                 \
            std::printf("FAIL %s:%d: %s=%g vs %s=%g\n", __FILE__, __LINE__, \
                        #a, _a, #b, _b);                                  \
            ++::test::failures();                                         \
        }                                                                 \
    } while (0)
