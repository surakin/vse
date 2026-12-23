#pragma once
// The game's world on the null device, for its tests.
#include "game_world.h"
#include "rhi/null/null_device.h"

struct GameRig
{
    vse::rhi::NullDevicePtr device = vse::rhi::CreateNullDevice(vse::rhi::NullDeviceOptions{});
    vse::renderer::MaterialSystem materials{device.Get(), vse::renderer::MaterialSystemDesc{}};
    vse::renderer::GBufferTemplates templates = vse::renderer::CreateGBufferTemplates(&materials);
    game::GameWorld world;
    vse::u64 ticks = 0;

    bool Load() { return world.Load(vse::StringView(GAME_PAK_FILE), device.Get(), &materials, templates, nullptr); }
};
