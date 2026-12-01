/* The config.h of this platform: libbacktrace's configure checks are answered once per platform and committed (VENDORED.md),
   so the build tool needs no configure step. Third-party code: it may name the compiler's own platform macro. */
#if defined(__APPLE__)
#include "macos/config.h"
#else
#include "linux/config.h"
#endif
