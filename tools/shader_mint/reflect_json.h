#pragma once

// Converts the JSON that `slangc -reflection-json` writes into a renderer::ShaderReflection, and cross-checks the
// result against the compiled SPIR-V so a reflection that disagrees with the module fails the build.

#include "renderer/shader_reflection.h"
#include "text.h"
#include "types.h"

namespace vse::shader_mint
{

// Parses `json_text` (the whole file) and fills `out`. Returns true on success; on failure `error` says why.
bool ReflectionFromJson(StringView json_text, renderer::ShaderReflection* out, Text* error);

// Checks the descriptor (set, binding) pairs, the compute local size and the vertex input locations in `reflection`
// against the decorations and execution modes in the SPIR-V words.
bool CrossCheckSpirv(const renderer::ShaderReflection& reflection, const u32* words, usize word_count, Text* error);

// Checks the register rule of the DXIL build (shaders/target_common.slang) against the reflection of the SPIR-V build:
// every binding at (set, binding) is the register `binding` of its class (constantBuffer, shaderResource,
// unorderedAccess or samplerState) in space `set`, and the push constant block, if any, is b0 in space 15. `dxil_json`
// is the whole `slangc -target dxil -reflection-json` file. Returns false with the reason in `error`.
bool CheckD3D12Registers(const renderer::ShaderReflection& reflection, StringView dxil_json, Text* error);

// Checks that every field of every block and structured buffer is at the same offset in the DXIL build as in the SPIR-V
// build, whose offsets the CPU writes at. A Direct3D 12 constant buffer packs differently: a struct starts on 16 bytes
// and a vector may not cross 16. Both arguments are whole `slangc -reflection-json` files. Returns false with the
// reason in `error`.
bool CheckD3D12Layout(StringView spirv_json, StringView dxil_json, Text* error);

// Fills the Metal slots of `reflection` (Phase 21 Day 299) from the Metal build's reflection (`metal_json`, the whole
// `slangc -target metal -reflection-json` file), matching bindings by name; `spirv_json` (the SPIR-V build's file)
// names the push-constant block. Sets `has_metal_slots` and validates the result (no two resources in one Metal slot).
// Returns false, with `reflection`'s slots unset, and the reason in `error`.
bool ApplyMetalSlots(renderer::ShaderReflection* reflection, StringView spirv_json, StringView metal_json, Text* error);

}  // namespace vse::shader_mint
