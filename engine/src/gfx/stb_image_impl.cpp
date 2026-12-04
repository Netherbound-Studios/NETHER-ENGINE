// The one translation unit that compiles stb_image's implementation.
// Third-party code: silence warnings we hold our own code to.

#if defined(_MSC_VER)
    #pragma warning(push, 0)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wall"
    #pragma GCC diagnostic ignored "-Wextra"
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image_config.h"

#if defined(_MSC_VER)
    #pragma warning(pop)
#elif defined(__clang__) || defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
