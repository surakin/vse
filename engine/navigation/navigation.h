#pragma once

//! The navigation module: a walkable-space mesh baked from a level, path queries over it, movement along the path,
//! avoidance between agents and dynamic obstacles. Design: `docs/superpowers/specs/2026-12-16-navigation-design.md`;
//! guide: `docs/guide/navigation.md`. The module is CPU-only and deterministic: the baked bytes and the paths are the
//! same at any thread count and on every platform the design names. This is the umbrella header: it includes the
//! others.

#include "navigation/nav_math.h"
#include "navigation/nav_settings.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "navigation/nav_types.h"
