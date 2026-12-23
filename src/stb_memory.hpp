/* Finlet's allocator as malloc, realloc and free, for the stb libraries: they free without a
   size, so it is kept before each block. */
#ifndef FINLET_SRC_STB_MEMORY_HPP
#define FINLET_SRC_STB_MEMORY_HPP

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "finlet/memory.hpp"

namespace {

constexpr std::size_t stb_header = std::max(alignof(std::max_align_t), sizeof(std::size_t));

[[maybe_unused]] void *stb_allocate(std::size_t bytes) {
    void *p = finlet::allocate(bytes + stb_header, stb_header);
    *static_cast<std::size_t *>(p) = bytes;
    return static_cast<std::byte *>(p) + stb_header;
}
[[maybe_unused]] void stb_release(void *p) {
    if (!p) return;
    void *block = static_cast<std::byte *>(p) - stb_header;
    finlet::release(block, *static_cast<std::size_t *>(block) + stb_header, stb_header);
}
[[maybe_unused]] void *stb_reallocate(void *p, std::size_t from, std::size_t to) {
    void *n = stb_allocate(to);
    if (p) std::memcpy(n, p, std::min(from, to));
    stb_release(p);
    return n;
}

}  // namespace

#endif
