#include "gfx/gfx.h"
#include "core/core.h"
const unsigned kGlow[] = {
#include "glow.spv.inc"
};
int Gfx() { return Core() + kOnly + static_cast<int>(kGlow[0] & 1u); }
