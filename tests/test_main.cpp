#include "test_harness.hpp"

#include <cstring>

namespace viz_test {

std::string& golden_override() {
    static std::string p;
    return p;
}
std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}
int& fail_count() {
    static int c = 0;
    return c;
}
bool& update_golden_flag() {
    static bool f = false;
    return f;
}
} // namespace viz_test

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--update-golden") == 0) {
            viz_test::update_golden_flag() = true;
        } else if (std::strcmp(argv[i], "--golden") == 0 && i + 1 < argc) {
            viz_test::golden_override() = argv[++i];
        }
    }

    int passed = 0, failed = 0;
    for (auto& t : viz_test::registry()) {
        const int before = viz_test::fail_count();
        std::fprintf(stdout, "[ RUN  ] %s\n", t.name);
        t.fn();
        if (viz_test::fail_count() == before) {
            std::fprintf(stdout, "[  OK  ] %s\n", t.name);
            passed++;
        } else {
            std::fprintf(stdout, "[ FAIL ] %s\n", t.name);
            failed++;
        }
    }

    std::fprintf(stdout, "\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
