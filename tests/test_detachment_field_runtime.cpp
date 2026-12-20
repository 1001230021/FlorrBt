#include "test_framework.h"
#include "Server/server.h"
#include "Server/Module/network_module.h"
#include "Server/Module/world_module.h"
#include "Server/Game/gamecontext.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/entities/portal.h"
#include "Server/Game/systems/detachment_field.h"
#include "Server/HotReload/hot_reload_snapshot.h"
#include "Server/Persistence/account_store.h"
#include "Engine/json_value.h"
#include "Shared/game_config.h"
#include <chrono>
#include <filesystem>
#include <string>

// This test is built as its own executable so the existing runtime-repair
// fixture can keep its private CServerTestAccess definition unchanged.
class CServerTestAccess
{
  public:
    std::filesystem::path account_path;
    CServer server;

    CServerTestAccess()
    {
        account_path = std::filesystem::temp_directory_path() /
            ("florrbt-detachment-account-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
        game_config::account_backend = "json";
        std::string account_error;
        CHECK(CAccountDataStore::Load(account_path, &account_error));
        game_config::garden_world_instances = game_config::ant_hel_world_instances =
            game_config::open_world_instances_per_map = 1;
        server.m_modules.clear();
        auto worlds = std::make_unique<IWorldModule>();
        server.m_p_world_module = worlds.get();
        auto network = std::make_unique<INetworkModule>(server);
        server.m_p_network_module = network.get();
        std::string error;
        CHECK(server.Extensions().Init(*network, *network, *network, error));
        server.m_p_game_context = std::make_unique<CGameContext>(*network, *network, *network, *network,
            server, server, server, server.Extensions());
        for (const auto& world : worlds->GetWorlds())
        {
            world->SetController(nullptr);
            world->ClearEntitiesForRestore();
            world->SetGameContext(server.m_p_game_context.get());
        }
        server.m_modules.push_back(std::move(worlds));
        server.m_modules.push_back(std::move(network));
    }

    ~CServerTestAccess()
    {
        server.GetNetworkModule()->ClearPlayersForRestore();
        for (CGameWorld* world : server.GetWorlds()) world->SetGameContext(nullptr);
        std::string ignored;
        CHECK(CAccountDataStore::ShutDown(&ignored));
    }

    CGameWorld& World() { return *server.GetMainWorld(); }
};

namespace
{
json_t* SavedWorlds(json_t* root)
{
    return json_object_get(json_object_get(json_object_get(root, "sections"), "worlds"), "data");
}

std::filesystem::path UniqueSnapshotPath()
{
    return std::filesystem::temp_directory_path() /
        ("florrbt-detachment-field-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
}

TEST(DetachmentFieldHotReloadRoundTripKeepsSparseStateAndReplaysPendingPulse)
{
    CServerTestAccess fixture;
    CGameWorld& world = fixture.World();
    const std::uint32_t world_id = world.GetId();
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Material, {0.2f, 8.f}));
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {0.7f, 480.f}));
    world.SetPallidEnabled(true);

    auto* owner = dynamic_cast<CPortal*>(world.InsertEntity(
        std::make_unique<CPortal>(&world, florrbt::Vector2f{640.f, 640.f}, 8.f, "detachment-field-owner")));
    CHECK(owner); if (!owner) return;
    const SEntityHandle owner_ref = owner->GetHandle();
    const SDetachmentSourceKey timed_key{7001, owner_ref};
    const SDetachmentSourceKey persistent_key{7002, owner_ref};
    const SDetachmentSourceKey pulse_key{7003, {}};
    auto& field = world.DetachmentField();
    CHECK(field.SetCellConcentration(EWorldPlane::Material, {32.f, 32.f}, 0.45f));
    CHECK(field.SetCellConcentration(EWorldPlane::Pallid, {224.f, 32.f}, 0.4f));
    CHECK(field.UpsertSource(timed_key,
        {EWorldPlane::Material, {640.f, 640.f}, 0.f, 0.5f, 0.f, 0.6f}));
    CHECK(field.UpsertSource(persistent_key,
        {EWorldPlane::Pallid, {-640.f, -640.f}, 0.f, 0.f, 0.25f, 0.f}));
    CHECK(field.AddPulse(pulse_key, EWorldPlane::Pallid, {32.f, 32.f}, 0.f, 0.1f));
    field.Advance(0.1);
    const auto expected = field.CaptureSnapshot();
    CHECK(expected.valid && expected.pending_pulses.size() == 1 && expected.sources.size() == 2);

    const std::filesystem::path path = UniqueSnapshotPath();
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(error.empty());

    SDetachmentFieldSnapshot empty;
    empty.backgrounds = {0.0, 0.6};
    CHECK(field.RestoreSnapshot(empty, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(error.empty());

    CGameWorld* restored_world = fixture.server.FindWorldById(world_id);
    CHECK(restored_world != nullptr);
    if (restored_world)
    {
        const auto restored = restored_world->DetachmentField().CaptureSnapshot();
        CHECK(restored.valid);
        CHECK(restored.sources.size() == expected.sources.size());
        CHECK(restored.pending_pulses.size() == 1);
        CHECK(restored.chunks.size() == expected.chunks.size());
        for (size_t index = 0; index < std::min(restored.chunks.size(), expected.chunks.size()); ++index)
            CHECK(restored.chunks[index].deviations == expected.chunks[index].deviations);
        CHECK_NEAR(restored.accumulator_seconds, 0.1, 0.000001);
        CHECK_NEAR(restored_world->GetBackground(EWorldPlane::Material), 0.7, 0.000001);
        CHECK_NEAR(restored_world->GetBackground(EWorldPlane::Pallid), 0.7, 0.000001);
        CHECK_NEAR(restored_world->SampleDetachmentEnvironment(EWorldPlane::Pallid, {224.f, 32.f}).equilibrium,
            0.4, .00002);
        CHECK(restored.sources[0].key.owner == owner_ref || restored.sources[1].key.owner == owner_ref);
        CHECK(restored_world->ResolveEntity(owner_ref) != nullptr);
        CHECK(restored_world->DetachmentField().AddPulse(pulse_key, EWorldPlane::Pallid, {32.f, 32.f}, 0.f, 0.1f) == false);

        restored_world->DetachmentField().Advance(0.1);
        CHECK_NEAR(restored_world->DetachmentField().Sample(EWorldPlane::Pallid, {32.f, 32.f}),
            .8 - .2 * std::exp(-.2 / 120.0), .00003);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

TEST(DetachmentFieldHotReloadMigratesLegacyAbsoluteChunksToRelativeValues)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    const auto world_id = world.GetId();
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {.75f, 480.f}));
    CHECK(world.DetachmentField().SetCellConcentration(EWorldPlane::Pallid, {32.f, 32.f}, .35f));
    const auto path = UniqueSnapshotPath();
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    json_error_t parse_error{};
    CJsonOwner root(json_load_file(path.string().c_str(), 0, &parse_error));
    CHECK(root.get());
    if (!root) return;
    auto* saved_worlds = SavedWorlds(root.get());
    for (const int version : {1, 2})
    {
        for (size_t world_index = 0; world_index < json_array_size(saved_worlds); ++world_index)
        {
            auto* saved_field = json_object_get(json_array_get(saved_worlds, world_index), "detachment_field");
            json_object_set_new(saved_field, "version", json_integer(version));
            auto* backgrounds = json_object_get(saved_field, "backgrounds");
            auto* chunks = json_object_get(saved_field, "chunks");
            for (size_t chunk_index = 0; chunk_index < json_array_size(chunks); ++chunk_index)
            {
                auto* chunk = json_array_get(chunks, chunk_index);
                const int plane = static_cast<int>(json_integer_value(json_object_get(chunk, "plane")));
                const double background = json_number_value(json_array_get(backgrounds, plane));
                const auto background_byte = static_cast<int>(std::lround(background * 255.0));
                CJsonOwner cells(json_array());
                std::string hex;
                constexpr char digits[] = "0123456789abcdef";
                for (size_t cell = 0; cell < 256; ++cell)
                {
                    const int absolute = cell == 0 ? static_cast<int>(std::lround(.35 * 255.0)) : background_byte;
                    json_array_append_new(cells.get(), json_integer(absolute));
                    hex.push_back(digits[absolute >> 4]);
                    hex.push_back(digits[absolute & 15]);
                }
                json_object_set_new(chunk, "cells", cells.release());
                json_object_set_new(chunk, "cells_hex", json_string(hex.c_str()));
            }
        }
        CHECK(json_dump_file(root.get(), path.string().c_str(), 0) == 0);
        CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
        auto* restored = fixture.server.FindWorldById(world_id);
        CHECK(restored);
        if (!restored) continue;
        CHECK_NEAR(restored->DetachmentField().Sample(EWorldPlane::Pallid, {32.f, 32.f}), .35, .002);
        CHECK(restored->ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {.5f, 480.f}));
        CHECK_NEAR(restored->DetachmentField().Sample(EWorldPlane::Pallid, {32.f, 32.f}), .10, .002);
        CHECK_NEAR(restored->DetachmentField().Sample(EWorldPlane::Pallid, {96.f, 32.f}), .5, .000001);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

TEST(DetachmentFieldHotReloadRejectsMalformedFieldBeforeReplacingWorldState)
{
    CServerTestAccess fixture;
    CGameWorld& world = fixture.World();
    auto& field = world.DetachmentField();
    const SDetachmentSourceKey pulse_key{9001, {}};
    CHECK(field.AddPulse(pulse_key, EWorldPlane::Material, {32.f, 32.f}, 0.f, 0.4f));
    field.Advance(0.2);
    const double before = field.Sample(EWorldPlane::Material, {32.f, 32.f});
    const auto revision = field.FieldRevision();

    const std::filesystem::path path = UniqueSnapshotPath();
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    if (!error.empty()) return;
    json_error_t parse_error{};
    json_t* root = json_load_file(path.string().c_str(), 0, &parse_error);
    CHECK(root != nullptr);
    if (!root) return;
    json_t* worlds = SavedWorlds(root);
    CHECK(json_is_array(worlds) && json_array_size(worlds) > 0);
    if (json_is_array(worlds) && json_array_size(worlds) > 0)
    {
        json_t* field_node = json_object_get(json_array_get(worlds, 0), "detachment_field");
        json_t* chunks = json_object_get(field_node, "chunks");
        CHECK(json_is_array(chunks) && json_array_size(chunks) > 0);
        if (json_is_array(chunks) && json_array_size(chunks) > 0)
        {
            json_t* duplicate = json_deep_copy(json_array_get(chunks, 0));
            CHECK(duplicate && json_array_append_new(chunks, duplicate) == 0);
        }
    }
    CHECK(json_dump_file(root, path.string().c_str(), JSON_INDENT(2)) == 0);
    json_decref(root);

    error.clear();
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(!error.empty());
    CHECK(field.FieldRevision() == revision);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, {32.f, 32.f}), before, 0.000001);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

TEST(DetachmentFieldHotReloadLegacyWorldUsesSavedScalarBackgrounds)
{
    CServerTestAccess fixture;
    CGameWorld& world = fixture.World();
    const std::uint32_t world_id = world.GetId();
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Material, {0.25f, 8.f}));
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {0.75f, 480.f}));
    const std::filesystem::path path = UniqueSnapshotPath();
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    if (!error.empty()) return;
    json_error_t parse_error{};
    json_t* root = json_load_file(path.string().c_str(), 0, &parse_error);
    CHECK(root != nullptr);
    if (!root) return;
    json_t* worlds = SavedWorlds(root);
    if (json_is_array(worlds) && json_array_size(worlds) > 0)
        json_object_del(json_array_get(worlds, 0), "detachment_field");
    CHECK(json_dump_file(root, path.string().c_str(), JSON_INDENT(2)) == 0);
    json_decref(root);

    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CGameWorld* restored = fixture.server.FindWorldById(world_id);
    CHECK(restored != nullptr);
    if (restored)
    {
        CHECK_NEAR(restored->DetachmentField().GetBackground(EWorldPlane::Material), 0.75, 0.000001);
        CHECK_NEAR(restored->DetachmentField().GetBackground(EWorldPlane::Pallid), 0.75, 0.000001);
        CHECK(restored->DetachmentField().CaptureSnapshot().chunks.empty());
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}
}
