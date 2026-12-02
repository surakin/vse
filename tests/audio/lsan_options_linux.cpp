#include "build_paths.h"

// Points LeakSanitizer at tests/audio/lsan.supp (a reason is documented for every entry there). Only consulted when the
// binary is built with -fsanitize=address; harmless otherwise.
extern "C" const char* __lsan_default_options()
{
    return vse::build_paths::ENGINE_AUDIO_LSAN_OPTIONS;
}
