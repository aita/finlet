/* stb_image and stb_image_write (third_party/stb), for the one file that includes this: with
   Finlet's allocator, and static, since a program that Finlet is linked into may have its own. */
#ifndef FINLET_SRC_STB_IMAGE_HPP
#define FINLET_SRC_STB_IMAGE_HPP

#include "stb_memory.hpp"

#define STBI_MALLOC(n) stb_allocate(n)
#define STBI_FREE(p) stb_release(p)
#define STBI_REALLOC_SIZED(p, from, to) stb_reallocate(p, from, to)
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_FAILURE_STRINGS
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION

#define STBIW_MALLOC(n) stb_allocate(n)
#define STBIW_FREE(p) stb_release(p)
#define STBIW_REALLOC_SIZED(p, from, to) stb_reallocate(p, from, to)
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION

#if defined(_MSC_VER)
#pragma warning(disable : 4505)    // a static function that is not used
#endif
#include "stb_image.h"
#include "stb_image_write.h"

#endif
