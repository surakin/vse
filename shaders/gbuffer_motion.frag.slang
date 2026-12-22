// gbuffer_motion.frag: gbuffer.frag that also gives each surface's screen motion (ENGINE_MOTION), for the temporal
// filter. A file of its own, so that the modules without motion stay as they were.
// permutation-options: NORMAL_MAP ALPHA_TEST VERTEX_COLOR

// The options are the included source's; naming them here tells the mint they are used.
#if defined(NORMAL_MAP) || defined(ALPHA_TEST) || defined(VERTEX_COLOR)
#endif
#define ENGINE_MOTION 1
#include "gbuffer.frag.slang"
