// The implementation of stb_truetype (third_party/stb), with Finlet's allocator.
#include <cstddef>

#include "finlet/memory.hpp"

namespace {

// (stb frees without a size: keep it before the block.)
constexpr std::size_t header = alignof(std::max_align_t) > sizeof(std::size_t) ? alignof(std::max_align_t)
                                                                              : sizeof(std::size_t);

void *stb_allocate(std::size_t bytes) {
    void *p = finlet::allocate(bytes + header, header);
    *static_cast<std::size_t *>(p) = bytes;
    return static_cast<std::byte *>(p) + header;
}

void stb_release(void *p) {
    if (!p) return;
    void *block = static_cast<std::byte *>(p) - header;
    finlet::release(block, *static_cast<std::size_t *>(block) + header, header);
}

}  // namespace

#define STBTT_malloc(x, u) ((void)(u), stb_allocate(x))
#define STBTT_free(x, u) ((void)(u), stb_release(x))
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
