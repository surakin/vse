#include "build_paths.h"

// Points LeakSanitizer at tests/rhi/lsan.supp (a reason is documented for every entry there). Only consulted when the
// binary is built with -fsanitize=address; harmless otherwise.
extern "C" const char* __lsan_default_options()
{
    return vse::build_paths::ENGINE_RHI_LSAN_OPTIONS;
}

#include "lsan_keep_driver_loaded.h"
