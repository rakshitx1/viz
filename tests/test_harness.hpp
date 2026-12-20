#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace viz_test {

std::string& golden_override();

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

// Defined in test_main.cpp — one definition per program.
std::vector<TestCase>& registry();
int& fail_count();
bool& update_golden_flag();

struct Registrar {
    Registrar(const char* n, std::function<void()> f) {
        registry().push_back({n, std::move(f)});
    }
};

} // namespace viz_test

#define TEST(Name)                                                                                                                                                                                     \
    static void test_##Name();                                                                                                                                                                         \
    static ::viz_test::Registrar reg_##Name{#Name, &test_##Name};                                                                                                                                      \
    static void test_##Name()

#define CHECK(Cond)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(Cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "  FAIL %s:%d  CHECK(%s)\n", __FILE__, __LINE__, #Cond);                                                                                                              \
            ::viz_test::fail_count()++;                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

#define CHECK_EQ(A, B)                                                                                                                                                                                 \
    do {                                                                                                                                                                                               \
        const auto _a = (A);                                                                                                                                                                           \
        const auto _b = (B);                                                                                                                                                                           \
        if (!(_a == _b)) {                                                                                                                                                                             \
            std::fprintf(stderr, "  FAIL %s:%d  CHECK_EQ(%s, %s)\n", __FILE__, __LINE__, #A, #B);                                                                                                      \
            ::viz_test::fail_count()++;                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

#define CHECK_MSG(Cond, ...)                                                                                                                                                                           \
    do {                                                                                                                                                                                               \
        if (!(Cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "  FAIL %s:%d  ", __FILE__, __LINE__);                                                                                                                                \
            std::fprintf(stderr, __VA_ARGS__);                                                                                                                                                         \
            std::fprintf(stderr, "\n");                                                                                                                                                                \
            ::viz_test::fail_count()++;                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)
