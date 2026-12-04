// The one translation unit that compiles stb_rect_pack and stb_truetype.
// Third-party code: silence warnings we hold our own code to.

#if defined(_MSC_VER)
    #pragma warning(push, 0)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wall"
    #pragma GCC diagnostic ignored "-Wextra"
#endif

#define STB_RECT_PACK_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype_config.h"

#if defined(_MSC_VER)
    #pragma warning(pop)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
