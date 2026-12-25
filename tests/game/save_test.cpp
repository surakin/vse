// Saving the level's play: a world that takes a save up goes on exactly as the one that saved and carried on, in a
// fight as at the start, and damaged, older and foreign bytes are refused.
#include "bytes/byte_writer.h"
#include "cstr/mem_ops.h"
#include "ecs/transform.h"
#include "game_watch.h"
#include "save_file.h"
#include "temp_dir.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

struct Loaded : Watch
{
    Loaded() { REQUIRE(Load()); }
};

// Fire and walk about, the same for both worlds: a function of the tick alone.
game::PlayerControls Play(u32 tick)
{
    game::PlayerControls c;
    c.move_z = tick / 90 % 2 == 0 ? -1.0f : 0.4f;
    c.move_x = tick / 60 % 3 == 0 ? 0.5f : -0.3f;
    c.turning = true;
    c.yaw = 3.14159265f + 0.6f * static_cast<f32>(tick / 40 % 5) - 1.2f;
    c.fire = tick % 50 < 25;
    return c;
}

// Saves `saved`, loads the bytes into `loaded`, and runs both `ticks` further, comparing after every one.
void GoOn(Loaded& saved, Loaded& loaded, u32 from, u32 ticks, jobs::Scheduler* scheduler = nullptr)
{
    bytes::ByteWriter bytes;
    REQUIRE(saved.world.Save(&bytes));
    REQUIRE(loaded.world.Restore(bytes.Bytes()));
    CHECK(loaded.world.StateHash() == saved.world.StateHash());
    for (u32 i = 0; i < ticks; ++i)
    {
        saved.Run(Play(from + i), 1);
        loaded.Run(Play(from + i), 1, scheduler);
        INFO("tick " << i << " after the save");
        REQUIRE(loaded.world.StateHash() == saved.world.StateHash());
        REQUIRE(loaded.world.Health() == saved.world.Health());
    }
    CHECK(loaded.NoScriptFailed());
    // All there is to the level, the scripts' own fields too: both would now write the same save.
    bytes::ByteWriter first;
    bytes::ByteWriter second;
    if (saved.world.Save(&first))
    {
        REQUIRE(loaded.world.Save(&second));
        REQUIRE(second.Size() == first.Size());
        CHECK(MemCompare(second.Bytes().Data(), first.Bytes().Data(), first.Size()) == 0);
    }
}

}  // namespace

TEST_CASE("Game save: the start of the level goes on the same", "[game][save]")
{
    Loaded saved;
    Loaded loaded;
    GoOn(saved, loaded, 0, 240);
}

TEST_CASE("Game save: a fight with the dead, shots in flight and the alarm goes on the same", "[game][save]")
{
    // Through the alarm, which brings more enemies, at several moments of the fight that follows.
    for (const u32 at : {0u, 1u, 2u, 3u, 37u, 200u})  // the first few are while events are under way
    {
        INFO("saved " << at << " ticks into the alarm");
        Loaded saved;
        saved.world.GiveRepeater(90);
        saved.world.PlacePlayer(Vec3(-35.0f, 0.0f, 0.0f));
        saved.Run(game::PlayerControls(), 1);
        game::PlayerControls use;
        use.use = true;
        saved.Run(use, 1);
        saved.world.PlacePlayer(Vec3(0.0f, 0.0f, 0.0f));
        game::PlayerControls second;
        second.select = 2;
        saved.Run(second, 1);
        saved.world.DamageEnemy(0, 1000);
        saved.world.PushCrate(0, Vec3(3.0f, 0.0f, 1.0f));
        for (u32 i = 0; i < at; ++i)
        {
            saved.Run(Play(i), 1);
        }
        REQUIRE(saved.world.Health() > 0);
        Loaded loaded;
        GoOn(saved, loaded, at, 240);
        CHECK(saved.world.Enemies() > 6);
        CHECK(loaded.world.Enemies() == saved.world.Enemies());
    }
}

TEST_CASE("Game save: saved on the very tick enemies arrive, with a shot still unheard", "[game][save]")
{
    Loaded saved;
    saved.world.PlacePlayer(Vec3(-35.0f, 0.0f, 0.0f));
    saved.Run(game::PlayerControls(), 1);
    const u32 before = saved.world.Enemies();
    game::PlayerControls both;
    both.use = true;
    both.fire = true;
    for (u32 i = 0; i < 60 && saved.world.Enemies() == before; ++i)
    {
        both.use = i == 0;
        saved.Run(both, 1);
    }
    REQUIRE(saved.world.Enemies() > before);
    bool shot_waits = false;
    for (const script::EventRecord& event : saved.world.Scripts().Events().Queued())
    {
        shot_waits = shot_waits || event.name.View() == StringView("shot");
    }
    REQUIRE(shot_waits);
    Loaded loaded;
    GoOn(saved, loaded, 0, 1);
}

TEST_CASE("Game save: the reactor's hold-out and its waves go on the same, on any thread count", "[game][save]")
{
    Loaded saved;
    saved.world.PlacePlayer(Vec3(-35.0f, 0.0f, 0.0f));
    saved.Run(game::PlayerControls(), 1);
    game::PlayerControls use;
    use.use = true;
    saved.Run(use, 1);
    saved.Run(game::PlayerControls(), 5);
    for (u32 i = 0; i < saved.world.Enemies(); ++i)
    {
        saved.world.DamageEnemy(i, 1000);  // those of the level, so that only the waves are left
    }
    saved.world.PlacePlayer(Vec3(0.0f, 0.0f, -29.0f));
    saved.Run(use, 1);
    saved.Run(game::PlayerControls(), 5);
    REQUIRE(saved.world.Phase() == game::LevelPhase::Holdout);
    for (u32 half = 0; half < 22; ++half)  // eleven seconds: the second wave is on its way
    {
        saved.Run(game::PlayerControls(), 30);
        if (half < 20)
        {
            for (u32 i = 0; i < saved.world.Enemies(); ++i)
            {
                saved.world.DamageEnemy(i, 1000);
            }
        }
    }
    REQUIRE(saved.world.Health() > 0);
    jobs::Scheduler scheduler(jobs::Scheduler::Config{4, false});
    Loaded loaded;
    GoOn(saved, loaded, 0, 600, &scheduler);
}

TEST_CASE("Game save: a save taken up can be saved and taken up again", "[game][save]")
{
    Loaded first;
    Loaded second;
    GoOn(first, second, 0, 60);
    Loaded third;
    GoOn(second, third, 60, 60);
}

TEST_CASE("Game save: damaged, older and late bytes are refused", "[game][save]")
{
    Loaded saved;
    saved.Run(game::PlayerControls(), 30);
    bytes::ByteWriter bytes;
    REQUIRE(saved.world.Save(&bytes));
    const ByteSpan whole = bytes.Bytes();
    const auto refused = [](ByteSpan data)
    {
        Loaded loaded;
        return !loaded.world.Restore(data);
    };
    CHECK(refused(ByteSpan()));
    CHECK(refused(ByteSpan(whole.Data(), whole.Size() / 2)));
    CHECK(refused(ByteSpan(whole.Data(), whole.Size() - 1)));
    Vector<byte> other;
    for (const byte one : whole)
    {
        other.Push(one);
    }
    other[4] = static_cast<byte>(static_cast<u8>(other[4]) + 1);  // the version
    CHECK(refused(ByteSpan(other.Data(), other.Size())));
    // Not into a world that has already played.
    Loaded late;
    late.Run(game::PlayerControls(), 1);
    CHECK_FALSE(late.world.Restore(whole));
    // Nothing is saved once it is over.
    saved.world.DamagePlayer(1000);
    bytes::ByteWriter after;
    CHECK_FALSE(saved.world.Save(&after));
    CHECK(after.Size() == 0);
}

TEST_CASE("Game save: the file is written whole, read back, and refused when damaged", "[game][save]")
{
    io_test::TempDir dir;
    const io::Path target = (dir / "deep").Join("save.db");
    const StringView path = target.View();
    Vector<byte> data;
    for (u32 i = 0; i < 300000; ++i)
    {
        data.Push(static_cast<byte>(i * 7));
    }
    Vector<byte> read;
    CHECK_FALSE(game::ReadSaveFile(path, &read));
    jobs::Scheduler scheduler(jobs::Scheduler::Config{2, false});
    game::SaveWriter writer;
    Vector<byte> copy;
    for (const byte one : data)
    {
        copy.Push(one);
    }
    REQUIRE(writer.Start(scheduler, path, Move(copy)));
    writer.Wait();
    bool written = false;
    REQUIRE(writer.Poll(&written));
    CHECK(written);
    CHECK_FALSE(writer.Poll(&written));
    REQUIRE(game::ReadSaveFile(path, &read));
    REQUIRE(read.Size() == data.Size());
    CHECK(MemCompare(read.Data(), data.Data(), data.Size()) == 0);
    // Written over, not added to.
    REQUIRE(game::WriteSaveFile(path, ByteSpan(data.Data(), 10)));
    REQUIRE(game::ReadSaveFile(path, &read));
    CHECK(read.Size() == 10);
    REQUIRE(io_test::WriteText(target, "not a database at all, whatever it is called"));
    CHECK_FALSE(game::ReadSaveFile(path, &read));
}

TEST_CASE("Game save: a file named without a folder is written beside the program", "[game][save]")
{
    const StringView path("game_save_test_bare.db");
    io::Path target;
    REQUIRE(io::Path::Parse(path, io::NativePathStyle(), &target));
    const byte one[3] = {static_cast<byte>(1), static_cast<byte>(2), static_cast<byte>(3)};
    const bool written = game::WriteSaveFile(path, ByteSpan(one, 3));
    Vector<byte> read;
    const bool back = written && game::ReadSaveFile(path, &read);
    static_cast<void>(io::Remove(target));
    CHECK(written);
    CHECK(back);
    CHECK(read.Size() == 3);
}

TEST_CASE("Game save: the weapons come back with those who hold them", "[game][save]")
{
    Loaded saved;
    Loaded loaded;
    saved.world.PlacePlayer(saved.world.PlayerPosition() + Vec3(0.0f, 0.0f, -12.0f));
    saved.Run(Play(0), 1);
    bytes::ByteWriter bytes;
    REQUIRE(saved.world.Save(&bytes));
    REQUIRE(loaded.world.Restore(bytes.Bytes()));
    const Vec3 player = loaded.world.PlayerPosition();
    // Before any tick: a weapon is in the player's hand, not where it was spawned.
    u32 near_player = 0;
    auto query = loaded.world.Entities().Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>>();
    query.ForEach(
        [&](const asset::EntityName& name, const ecs::LocalTransform& at)
        {
            const f32 dx = static_cast<f32>(at.position.x) - player.x;
            const f32 dz = static_cast<f32>(at.position.z) - player.z;
            near_player += name.name.View() == StringView("weapon") && dx * dx + dz * dz < 4.0f ? 1u : 0u;
        });
    CHECK(near_player == 2);  // the rifle and the repeater
}
