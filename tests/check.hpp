/*
 * Finlet's test runner: TEST(name) defines a test; CHECK(e), CHECK_EQ(a, b) and
 * CHECK_NEAR(a, b, eps) record a failure and go on. main.cpp runs every test,
 * or those named on the command line.
 */
#ifndef FINLET_TESTS_CHECK_HPP
#define FINLET_TESTS_CHECK_HPP

#include <vector>

namespace check {

struct Test {
    const char *name;
    void (*fn)();
};

std::vector<Test> &tests() noexcept;
void fail(const char *file, int line, const char *what) noexcept;
void fail_eq(const char *file, int line, const char *what, long long a, long long b) noexcept;
void fail_near(const char *file, int line, const char *what, double a, double b) noexcept;

struct Register {
    Register(const char *name, void (*fn)()) noexcept { tests().push_back({name, fn}); }
};

}  // namespace check

#define TEST(name)                                                 \
    static void name();                                            \
    static const check::Register name##_registered(#name, &name); \
    static void name()

#define CHECK(e) ((e) ? (void)0 : check::fail(__FILE__, __LINE__, #e))

#define CHECK_EQ(a, b)                                                            \
    do {                                                                          \
        long long check_a_ = static_cast<long long>(a);                           \
        long long check_b_ = static_cast<long long>(b);                           \
        if (check_a_ != check_b_)                                                 \
            check::fail_eq(__FILE__, __LINE__, #a " == " #b, check_a_, check_b_); \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                      \
    do {                                                                           \
        double check_a_ = static_cast<double>(a);                                  \
        double check_b_ = static_cast<double>(b);                                  \
        double check_d_ = check_a_ - check_b_;                                     \
        if (check_d_ > (eps) || check_d_ < -(eps))                                 \
            check::fail_near(__FILE__, __LINE__, #a " ~= " #b, check_a_, check_b_); \
    } while (0)

#endif
