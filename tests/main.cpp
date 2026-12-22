#include <cstdio>
#include <cstring>

#include "check.hpp"

namespace check {

static int failures = 0;

std::vector<Test> &tests() noexcept {
    static std::vector<Test> all;
    return all;
}

void fail(const char *file, int line, const char *what) noexcept {
    ++failures;
    std::printf("  FAIL %s:%d: %s\n", file, line, what);
}

void fail_eq(const char *file, int line, const char *what, long long a, long long b) noexcept {
    ++failures;
    std::printf("  FAIL %s:%d: %s (%lld != %lld)\n", file, line, what, a, b);
}

void fail_near(const char *file, int line, const char *what, double a, double b) noexcept {
    ++failures;
    std::printf("  FAIL %s:%d: %s (%g vs %g)\n", file, line, what, a, b);
}

}  // namespace check

int main(int argc, char **argv) {
    int run = 0;
    int failed = 0;
    for (const check::Test &t : check::tests()) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc && !wanted; ++i) wanted = std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        int before = check::failures;
        t.fn();
        ++run;
        if (check::failures != before) {
            ++failed;
            std::printf("%s: FAILED\n", t.name);
        }
    }
    std::printf("%d tests, %d failed\n", run, failed);
    return failed == 0 && run > 0 ? 0 : 1;
}
