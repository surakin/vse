#pragma once

//! The particle module: effects as emitter descriptions, simulated on the GPU when the device can, else on the CPU.
//!
//! The design is in `docs/superpowers/specs/2026-12-19-particles-design.md` and the guide in
//! `docs/guide/particles.md`. This is the umbrella header: it includes the others.

#include "particles/emitter_desc.h"
#include "particles/particle_blob.h"
#include "particles/particle_components.h"
#include "particles/particle_buffer.h"
#include "particles/particle_cpu.h"
#include "particles/particle_collision.h"
#include "particles/particle_curve.h"
#include "particles/particle_force.h"
#include "particles/particle_loader.h"
#include "particles/particle_look.h"
#include "particles/particle_shape.h"
#include "particles/particle_random.h"
#include "particles/particle_settings.h"
#include "particles/particle_sort.h"
#include "particles/particle_status.h"
#include "particles/particle_types.h"
#include "particles/particle_system.h"
#include "particles/particle_world.h"
