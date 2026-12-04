/* The one translation unit that compiles stb_vorbis (Ogg Vorbis decoder).
   Third-party code: silence warnings we hold our own code to. */

#if defined(_MSC_VER)
    #pragma warning(push, 0)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wall"
    #pragma GCC diagnostic ignored "-Wextra"
    #pragma GCC diagnostic ignored "-Wpedantic"
#endif

#define STB_VORBIS_NO_STDIO
#include <stb_vorbis.c>

#if defined(_MSC_VER)
    #pragma warning(pop)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
