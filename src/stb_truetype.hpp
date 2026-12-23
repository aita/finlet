/* stb_truetype (third_party/stb), for the one file that includes this: with Finlet's allocator, and
   static, since a program that Finlet is linked into may have its own. */
#ifndef FINLET_SRC_STB_TRUETYPE_HPP
#define FINLET_SRC_STB_TRUETYPE_HPP

#include "stb_memory.hpp"

#define STBTT_malloc(x, u) ((void)(u), stb_allocate(x))
#define STBTT_free(x, u) ((void)(u), stb_release(x))
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION

#if defined(_MSC_VER)
#pragma warning(disable : 4505)    // a static function that is not used
#endif
#include "stb_truetype.h"

#endif
