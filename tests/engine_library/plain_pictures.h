/* For the hosts that check pixels: the engine setting that draws a scene's frames without the temporal filter, so
 * that a picture depends on its own frame only. */
#ifndef ENGINE_TEST_PLAIN_PICTURES_H
#define ENGINE_TEST_PLAIN_PICTURES_H

#include "engine/engine_c.h"

#define PLAIN_PICTURES_ENTRY {{"renderer.antialiasing", 21}, {"off", 3}}

#endif
