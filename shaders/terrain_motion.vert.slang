// terrain_motion.vert: terrain.vert that also gives each surface's screen motion (ENGINE_MOTION), for the temporal
// filter. A file of its own, so that the modules without motion stay as they were.

#define ENGINE_MOTION 1
#include "terrain.vert.slang"
