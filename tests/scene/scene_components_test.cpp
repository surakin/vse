// The scene's components in the storage registry (Phase 27 Day 456): they register, save and load.
#include <catch2/catch_test_macros.hpp>

#include "animation/components.h"
#include "ecs/transform.h"
#include "scene/components.h"
#include "scene/scene_components.h"
#include "storage/builtin_components.h"
#include "storage/identity.h"
#include "storage/memory_store.h"
#include "storage/world_storage.h"

using namespace vse;

TEST_CASE("Scene components: a light, a camera and a hidden tag are saved and loaded", "[scene][storage]")
{
    storage::ComponentRegistry registry;
    REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
    REQUIRE(scene::RegisterSceneComponents(&registry).Ok());
    CHECK(registry.FindByName("light_source") != nullptr);
    CHECK(registry.FindByName("camera") != nullptr);
    CHECK(registry.FindByName("hidden")->IsTag());
    CHECK(registry.FindByName("no_shadow")->IsTag());
    CHECK(registry.FindByName("shadow_only")->IsTag());
    CHECK_FALSE(scene::RegisterSceneComponents(&registry).Ok());  // registered already

    ecs::World world;
    storage::KeyIndex index;
    storage::KeyGenerator generator = storage::KeyGenerator::Seeded(3);
    scene::LightSource light;
    light.type = renderer::LightType::Point;
    light.intensity = 3.5f;
    light.radius = 7.0f;
    light.casts_shadows = false;
    const ecs::Entity e = world.Create(storage::EntityKeyComponent{generator.Next()}, light, scene::Camera(),
                                       scene::Hidden());
    REQUIRE(e.IsValid());
    storage::MemoryStore store;
    storage::WorldStorage storage(registry, store);
    REQUIRE(storage.Save(world, index, storage::SaveOptions(), nullptr).Ok());

    ecs::World loaded;
    storage::KeyIndex loaded_index;
    REQUIRE(storage.Load(loaded, loaded_index, storage::LoadOptions(), nullptr).Ok());
    usize found = 0;
    loaded.Query<ecs::Read<scene::LightSource>, ecs::Read<scene::Camera>, ecs::With<scene::Hidden>>().ForEach(
        [&](ecs::Entity, const scene::LightSource& l, const scene::Camera& c)
        {
            CHECK(l.type == renderer::LightType::Point);
            CHECK(l.intensity == 3.5f);
            CHECK(l.radius == 7.0f);
            CHECK_FALSE(l.casts_shadows);
            CHECK(c.far_plane == 1000.0f);
            ++found;
        });
    CHECK(found == 1);
}

// Phase 35 Day 647: the switch came with version 3; a light stored before it casts.
TEST_CASE("Scene components: lights of versions 1 and 2 load with the shadow switch on", "[scene][storage]")
{
    storage::ComponentRegistry registry;
    REQUIRE(scene::RegisterSceneComponents(&registry).Ok());
    const storage::RegisteredComponent* component = registry.FindByName("light_source");
    REQUIRE(component != nullptr);
    CHECK(component->Version() == 3);
    scene::LightSource written;
    written.type = renderer::LightType::Spot;
    written.intensity = 3.5f;
    written.radius = 7.0f;
    written.inner_cone = 0.25f;
    written.outer_cone = 0.5f;
    written.casts_shadows = false;
    bytes::ByteWriter out;
    REQUIRE(component->Encode(&written, out, storage::CodecLimits()).Ok());
    const ByteSpan record = out.Bytes();
    // A version adds its fields at the end: an older record is a shorter one.
    const usize sizes[] = {record.Size() - 9, record.Size() - 1, record.Size()};
    for (u32 version = 1; version <= 3; ++version)
    {
        CAPTURE(version);
        const ByteSpan old(record.Data(), sizes[version - 1]);
        scene::LightSource loaded;
        loaded.casts_shadows = version == 3;  // the load must set it
        REQUIRE(component->DecodeRecord(version, old, &loaded, storage::CodecLimits()).Ok());
        CHECK(loaded.type == renderer::LightType::Spot);
        CHECK(loaded.intensity == 3.5f);
        CHECK(loaded.radius == 7.0f);
        CHECK(loaded.inner_cone == (version == 1 ? 0.0f : 0.25f));
        CHECK(loaded.outer_cone == (version == 1 ? 0.7853981634f : 0.5f));
        CHECK(loaded.casts_shadows == (version != 3));
        // A record cut short is refused, not guessed.
        const ByteSpan cut(record.Data(), sizes[version - 1] - 1);
        CHECK_FALSE(component->DecodeRecord(version, cut, &loaded, storage::CodecLimits()).Ok());
    }
}

// glTF coverage Day 8: morph weights are a stored component (the animation module's, which writes them on Day 9); a
// saved entity keeps its count and weights.
TEST_CASE("Scene components: morph weights are saved and loaded", "[scene][storage]")
{
    storage::ComponentRegistry registry;
    REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
    REQUIRE(animation::RegisterAnimationComponents(&registry).Ok());
    REQUIRE(registry.FindByName("morph_weights") != nullptr);
    ecs::World world;
    storage::KeyIndex index;
    storage::KeyGenerator generator = storage::KeyGenerator::Seeded(4);
    animation::MorphWeights weights;
    weights.count = 3;
    weights.weights[0] = 0.25f;
    weights.weights[2] = -1.0f;
    REQUIRE(world.Create(storage::EntityKeyComponent{generator.Next()}, weights).IsValid());
    storage::MemoryStore store;
    storage::WorldStorage storage(registry, store);
    REQUIRE(storage.Save(world, index, storage::SaveOptions(), nullptr).Ok());
    ecs::World loaded;
    storage::KeyIndex loaded_index;
    REQUIRE(storage.Load(loaded, loaded_index, storage::LoadOptions(), nullptr).Ok());
    u32 found = 0;
    loaded.Query<ecs::Read<animation::MorphWeights>>().ForEach(
        [&](ecs::Entity, const animation::MorphWeights& w)
        {
            ++found;
            CHECK(w.count == 3);
            CHECK(w.weights[0] == 0.25f);
            CHECK(w.weights[1] == 0.0f);
            CHECK(w.weights[2] == -1.0f);
        });
    CHECK(found == 1);
}
