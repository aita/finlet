/*
 * A configuration that gives Finlet types of "a program's own", as an engine
 * would: double-precision vectors and rectangles, a float colour, and an
 * allocator that counts. The tests run under it as well as under the default
 * types (CMake target finlet_tests_foreign), so the injection keeps working.
 */
#ifndef FINLET_TESTS_FOREIGN_CONFIG_HPP
#define FINLET_TESTS_FOREIGN_CONFIG_HPP

#include <cstddef>
#include <new>

namespace foreign {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

struct Box {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

struct Margins {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

struct Rgba {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

inline std::size_t live_bytes = 0;
inline std::size_t allocations = 0;

inline void *allocate(std::size_t bytes, std::size_t alignment) {
    live_bytes += bytes;
    ++allocations;
    return ::operator new(bytes, std::align_val_t{alignment});
}

inline void release(void *p, std::size_t bytes, std::size_t alignment) noexcept {
    live_bytes -= bytes;
    ::operator delete(p, bytes, std::align_val_t{alignment});
}

}  // namespace foreign

#define FINLET_VEC2 foreign::Point
#define FINLET_RECT foreign::Box
#define FINLET_EDGES foreign::Margins
#define FINLET_COLOR foreign::Rgba
#define FINLET_ALLOC(bytes, alignment) foreign::allocate(bytes, alignment)
#define FINLET_FREE(p, bytes, alignment) foreign::release(p, bytes, alignment)

#endif
