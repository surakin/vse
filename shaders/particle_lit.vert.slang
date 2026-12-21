// particle_lit.vert: particle.vert with the frame's lights on a sphere impostor (an emitter whose look is `lit`). A
// variant of its own, so the unlit shader has no branch and no extra interpolator.
#define ENGINE_PARTICLE_LIT
#include "particle.vert.slang"
