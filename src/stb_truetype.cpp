// The implementation of stb_truetype (third_party/stb), with Finlet's allocator.
#include "stb_memory.hpp"

#define STBTT_malloc(x, u) ((void)(u), stb_allocate(x))
#define STBTT_free(x, u) ((void)(u), stb_release(x))
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
