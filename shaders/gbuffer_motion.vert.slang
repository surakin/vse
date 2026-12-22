// gbuffer_motion.vert: gbuffer.vert that also gives each surface's screen motion (ENGINE_MOTION), for the temporal
// filter. A file of its own, so that the modules without motion stay as they were.
// permutation-options: VERTEX_COLOR SKINNED INSTANCED

// The options are the included source's; naming them here tells the mint they are used.
#if defined(VERTEX_COLOR) || defined(SKINNED) || defined(INSTANCED)
#endif
#define ENGINE_MOTION 1
#include "gbuffer.vert.slang"
