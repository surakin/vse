// shadow_terrain.vert: terrain.vert drawing depth only into a shadow tile (ENGINE_SHADOW; renderer::TerrainPass). A file
// of its own, so that the other modules stay as they were.

#define ENGINE_SHADOW 1
#include "terrain.vert.slang"
