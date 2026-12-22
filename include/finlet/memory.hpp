/*
 * Where Finlet's memory comes from. Every allocation of Finlet's own containers
 * goes through finlet::allocate and finlet::release. By default they are the
 * global operator new and delete; a build's <finlet_config.hpp> (see types.hpp)
 * may define both of
 *     FINLET_ALLOC(bytes, alignment)        -> void *   (never null: fail by stopping the program)
 *     FINLET_FREE(pointer, bytes, alignment)
 * to give Finlet an engine's allocator instead.
 */
#ifndef FINLET_MEMORY_HPP
#define FINLET_MEMORY_HPP

#include <cstddef>
#include <new>
#include <vector>

#include "finlet/types.hpp"   // (includes the config header)

#if defined(FINLET_ALLOC) != defined(FINLET_FREE)
#error "define both FINLET_ALLOC and FINLET_FREE, or neither"
#endif

namespace finlet {

inline void *allocate(std::size_t bytes, std::size_t alignment) {
#if defined(FINLET_ALLOC)
    return FINLET_ALLOC(bytes, alignment);
#else
    return ::operator new(bytes, std::align_val_t{alignment});
#endif
}

inline void release(void *p, std::size_t bytes, std::size_t alignment) noexcept {
#if defined(FINLET_FREE)
    FINLET_FREE(p, bytes, alignment);
#else
    ::operator delete(p, bytes, std::align_val_t{alignment});
#endif
}

template <class T>
struct Allocator {
    using value_type = T;
    Allocator() noexcept = default;
    template <class U>
    Allocator(const Allocator<U> &) noexcept {}
    T *allocate(std::size_t n) { return static_cast<T *>(finlet::allocate(n * sizeof(T), alignof(T))); }
    void deallocate(T *p, std::size_t n) noexcept { finlet::release(p, n * sizeof(T), alignof(T)); }
    template <class U>
    friend bool operator==(const Allocator &, const Allocator<U> &) noexcept { return true; }
};

template <class T>
using Vector = std::vector<T, Allocator<T>>;

}  // namespace finlet

#endif
