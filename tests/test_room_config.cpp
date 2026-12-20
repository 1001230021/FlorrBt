// 等待房配置核心：原子提交、生效值来源、权限与修订号。
// 不启动服务器、不联网；使用真实控制器工厂与真实 schema。
#include "test_framework.h"
#include "Server/Game/controller_params.h"
#include "Server/Game/entities/mob.h"
#include "Server/Game/controllers/mob_pvp/mob_pvp_controller.h"
#include "Server/Game/controllers/waiting/waiting_controller.h"
#include "Server/Game/controllers/world_controller_factory.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/player.h"

#include <memory>
#include <jansson.h>
#include <filesystem>

bool RegisterMobs(std::string& error);

namespace
{
struct RoomFixture
{
    std::unique_ptr<CGameWorld> world;
    CWaitingController* waiting = nullptr;
    std::unique_ptr<CPlayer> owner;
    std::unique_ptr<CPlayer> guest;

    explicit RoomFixture(std::string_view controller_key = world_controller_keys::pvp)
    {
        std::string error;
        CHECK(RegisterMobs(error));
        SWaitingControllerConfig config;
        config.room_code = 7;
        config.game_map_path = "data/maps/test.tmj";
        config.game_controller_key = std::string(controller_key);
        config.release_policy = EWaitingReleasePolicy::Disabled;
        auto controller = std::make_unique<CWaitingController>(config);
        waiting = controller.get();
        world = std::make_unique<CGameWorld>("data/maps/waiting_room.tmj", 1);
        world->SetController(std::move(controller), false);
        owner = std::make_unique<CPlayer>(sf::TcpSocket{}, 1, "owner");
        guest = std::make_unique<CPlayer>(sf::TcpSocket{}, 2, "guest");
        if (!owner || !guest) return;
        owner->Authenticate("owner");
        guest->Authenticate("guest");
    }

    SConfigApplyResult Apply(CPlayer& player, std::initializer_list<SConfigChange> changes)
    {
        return waiting->ApplyConfigChanges(player, std::vector<SConfigChange>(changes));
    }
};
}

TEST(RoomConfigRequiresExplicitAtomicCommit)
{
    RoomFixture room;
    if (!room.waiting) return;
    const std::string before_map = room.waiting->GetConfig().game_map_path;
    const std::string before_controller = room.waiting->GetConfig().game_controller_key;
    const std::uint32_t before_revision = room.waiting->GetConfig().config_revision;

    // 一条合法 + 一条非法：整单拒绝，任何字段都不应变化。
    const auto result = room.Apply(*room.owner, {
        {"room.map", "data/maps/garden.tmj", false},
        {"controller.start_team", "0", false},
    });
    CHECK(!result.ok);
    CHECK(!result.errors.empty());
    CHECK(result.errors.front().path == "controller.start_team");
    CHECK(room.waiting->GetConfig().game_map_path == before_map);
    CHECK(room.waiting->GetConfig().game_controller_key == before_controller);
    CHECK(room.waiting->GetConfig().config_revision == before_revision);

    const auto ok = room.Apply(*room.owner, {
        {"room.map", "data/maps/garden.tmj", false},
        {"controller.start_team", "4", false},
    });
    CHECK(ok.ok);
    CHECK(room.waiting->GetConfig().game_map_path == "data/maps/garden.tmj");
    CHECK(room.waiting->GetConfig().config_revision == before_revision + 1);
    CHECK(room.waiting->GetConfig().game_controller_params.GetInt("start_team", 0) == 4);
}

TEST(RoomConfigRejectsCrossFieldConflict)
{
    RoomFixture room;
    if (!room.waiting) return;
    // 观战阵营落在参赛区间内，必须整单拒绝。
    const auto result = room.Apply(*room.owner, {
        {"controller.start_team", "2", false},
        {"controller.spectator_team", "3", false},
    });
    CHECK(!result.ok);
    CHECK(room.waiting->GetConfig().config_revision == 0);
    CHECK(room.waiting->GetConfig().game_controller_params.Get("start_team").empty());
}

TEST(RoomConfigResetFallsBackToConfigDefault)
{
    RoomFixture room;
    if (!room.waiting) return;
    CHECK(room.Apply(*room.owner, {{"controller.start_team", "9", false}}).ok);
    std::string source;
    CHECK(room.waiting->EffectiveValue("controller.start_team", source) == "9");
    CHECK(source == "explicit");

    CHECK(room.Apply(*room.owner, {{"controller.start_team", "9", true}}).ok);
    const std::string effective = room.waiting->EffectiveValue("controller.start_team", source);
    CHECK(room.waiting->GetConfig().game_controller_params.Get("start_team").empty());
    CHECK(source != "explicit");
    CHECK(!effective.empty());
}

TEST(RoomConfigOwnerOnlyEditsAndStarts)
{
    RoomFixture room;
    if (!room.waiting) return;
    // 旧房间没有房主：保持任何人可编辑。
    CHECK(room.waiting->CanEditConfig(*room.guest));
    CHECK(room.Apply(*room.guest, {{"room.min_players", "2", false}}).ok);

    room.waiting->SetOwner("owner", 11);
    CHECK(room.waiting->CanEditConfig(*room.owner));
    CHECK(room.waiting->CanStartRoom(*room.owner));
    CHECK(!room.waiting->CanEditConfig(*room.guest));
    CHECK(!room.waiting->CanStartRoom(*room.guest));
    const auto result = room.Apply(*room.guest, {{"room.min_players", "3", false}});
    CHECK(!result.ok);
    CHECK(result.errors.front().code == SConfigErrorCode::Permission);
    CHECK(room.waiting->GetConfig().minimum_player_count == 2);
}

TEST(RoomConfigLocksAfterStartAndDropsStaleControllerParams)
{
    // 以 EOU 开局参数建房间，再切到 PvP，验证旧参数被清理。
    std::string error;
    CHECK(RegisterMobs(error));
    SWaitingControllerConfig config;
    config.room_code = 8;
    config.game_map_path = "data/maps/test.tmj";
    config.game_controller_key = std::string(world_controller_keys::ant_kingdom);
    config.release_policy = EWaitingReleasePolicy::Disabled;
    auto controller = std::make_unique<CWaitingController>(config);
    CWaitingController& waiting = *controller;
    CGameWorld world("data/maps/waiting_room.tmj", 2);
    world.SetController(std::move(controller), false);
    CPlayer owner(sf::TcpSocket{}, 3, "owner3");
    owner.Authenticate("owner3");

    CHECK(waiting.ApplyConfigChanges(owner, {{"controller.pheromone_group_count", "5", false}}).ok);
    CHECK(waiting.GetConfig().game_controller_params.Contains("pheromone_group_count"));

    // 切到 PvP：pheromone_group_count 不在新 schema 中，必须被清理。
    CHECK(waiting.ApplyConfigChanges(owner, {{"room.controller", "pvp", false}}).ok);
    CHECK(!waiting.GetConfig().game_controller_params.Contains("pheromone_group_count"));

    SWaitingControllerConfig started_config = waiting.GetConfig();
    started_config.destination_world_id = 99;
    CWaitingController started(started_config);
    const auto result = started.ApplyConfigChanges(owner, {{"room.min_players", "4", false}});
    CHECK(!result.ok);
    CHECK(result.errors.front().code == SConfigErrorCode::Locked);
}

TEST(RoomConfigSchemaCoversRoomAndControllerFields)
{
    RoomFixture room;
    if (!room.waiting) return;
    const std::string schema = room.waiting->BuildConfigSchemaJson();
    CHECK(schema.find("\"room.map\"") != std::string::npos);
    CHECK(schema.find("\"room.controller\"") != std::string::npos);
    CHECK(schema.find("\"controller.start_team\"") != std::string::npos);
    CHECK(schema.find("\"control\":\"slider\"") != std::string::npos);
    // 地图、玩法、开局方式必须带可选值，客户端才能渲染下拉而不是文本框。
    CHECK(schema.find("\"type\":\"enum\"") != std::string::npos);
    CHECK(schema.find("\"options\":[") != std::string::npos);
    CHECK(schema.find("\"value\":\"data/maps/garden.tmj\"") != std::string::npos);
    CHECK(schema.find("\"value\":\"world_controller.pvp\"") != std::string::npos);
    CHECK(schema.find("\"value\":\"minimum_players\"") != std::string::npos);

    const std::string state = room.waiting->BuildConfigStateJson();
    CHECK(state.find("\"revision\":0") != std::string::npos);
    CHECK(state.find("\"canEdit\":false") != std::string::npos);
    CHECK(state.find("\"source\":\"config-default\"") != std::string::npos);
    CHECK(state.find("\"source\":\"explicit\"") != std::string::npos);

    const std::string owner_state = room.waiting->BuildConfigStateJson(room.owner.get());
    CHECK(owner_state.find("\"canEdit\":true") != std::string::npos);
    CHECK(owner_state.find("\"canStart\":true") != std::string::npos);
}

TEST(RoomAccessPolicyComesFromTheTargetController)
{
    std::string error;
    CHECK(RegisterMobs(error));
    // PvP 默认仅房主；沙盒未启用权限管理时允许所有人配置。
    SWaitingControllerConfig config;
    config.room_code = 9;
    config.game_map_path = "data/maps/test.tmj";
    config.game_controller_key = std::string(world_controller_keys::sandbox);
    auto controller = std::make_unique<CWaitingController>(config);
    CWaitingController& waiting = *controller;
    CGameWorld world("data/maps/waiting_room.tmj", 3);
    world.SetController(std::move(controller), false);
    CPlayer owner(sf::TcpSocket{}, 4, "sandbox-owner");
    CPlayer guest(sf::TcpSocket{}, 5, "sandbox-guest");
    owner.Authenticate("sandbox-owner");
    guest.Authenticate("sandbox-guest");
    waiting.SetOwner("sandbox-owner", 0);

    CHECK(waiting.CanEditConfig(owner));
    CHECK(waiting.CanEditConfig(guest)); // 沙盒默认开放

    CHECK(waiting.ApplyConfigChanges(owner, {{"controller.enable_permission", "1", false}}).ok);
    CHECK(waiting.CanEditConfig(owner));
    CHECK(!waiting.CanEditConfig(guest)); // 开启权限后只有房主
}

TEST(RoomConfigCommandKeyAliasesMapToPaths)
{
    RoomFixture room;
    if (!room.waiting) return;
    std::string path;
    CHECK(room.waiting->ResolveCommandKey("map", path) && path == "room.map");
    CHECK(room.waiting->ResolveCommandKey("controller", path) && path == "room.controller");
    CHECK(room.waiting->ResolveCommandKey("min_players", path) && path == "room.min_players");
    CHECK(room.waiting->ResolveCommandKey("start_team", path) && path == "controller.start_team");
    CHECK(!room.waiting->ResolveCommandKey("map_path", path));
    CHECK(!room.waiting->ResolveCommandKey("pheromone_group_count", path));
    // 下拉选项发送规范值，不仅要在 schema 中出现，还必须可实际提交。
    CHECK(room.Apply(*room.owner, {{"room.policy", "minimum_players", false}}).ok);
    CHECK(room.waiting->GetConfig().release_policy == EWaitingReleasePolicy::MinimumPlayers);
}

TEST(RoomConfigAdvertisedControllersCanAllBeApplied)
{
    RoomFixture room(world_controller_keys::mob_pvp);
    const std::string schema = room.waiting->BuildConfigSchemaJson();
    std::unique_ptr<json_t, decltype(&json_delete)> data(json_loads(schema.c_str(), 0, nullptr), json_delete);
    CHECK(data); if (!data) return;
    const json_t* fields = json_object_get(data.get(), "fields");
    const json_t* options = nullptr;
    for (std::size_t index = 0; index < json_array_size(fields); ++index)
    {
        const json_t* field = json_array_get(fields, index);
        const char* path = json_string_value(json_object_get(field, "path"));
        if (path && std::string_view(path) == "room.controller") options = json_object_get(field, "options");
    }
    CHECK(json_array_size(options) == std::size(map_declarations::kCreatableControllers));
    for (std::size_t index = 0; index < json_array_size(options); ++index)
    {
        const char* value = json_string_value(json_object_get(json_array_get(options, index), "value"));
        CHECK(value); if (!value) continue;
        CHECK(map_declarations::ControllerKeyForName(value) == value);
        const auto result = room.Apply(*room.owner, {{"room.controller", value, false}});
        CHECK(result.ok);
        CHECK(room.waiting->GetConfig().game_controller_key == value);
    }
    const auto before = room.waiting->GetConfig().game_controller_key;
    CHECK(!room.Apply(*room.owner, {{"room.controller", "world_controller.unknown", false}}).ok);
    CHECK(!room.Apply(*room.owner, {{"room.controller", "world_controller.waiting", false}}).ok);
    CHECK(room.waiting->GetConfig().game_controller_key == before);
    CHECK(map_declarations::ControllerKeyForName("open") == world_controller_keys::open);
    CHECK(map_declarations::ControllerKeyForName("mob_pvp") == world_controller_keys::mob_pvp);
}

TEST(RoomConfigMapCatalogIncludesUnregisteredLocalMaps)
{
    RoomFixture room;
    const std::string schema = room.waiting->BuildConfigSchemaJson();
    CHECK(schema.find("data/maps/pvp_altar.tmj") != std::string::npos);
    CHECK(schema.find("data/maps/ocean.tmj") != std::string::npos);
    for (const auto& entry : std::filesystem::directory_iterator("data/maps"))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".tmj") continue;
        CHECK(schema.find(entry.path().generic_string()) != std::string::npos);
    }
    CHECK(room.Apply(*room.owner, {{"room.map", "data/maps/pvp_altar.tmj", false},
                                  {"room.controller", "world_controller.mob_pvp", false}}).ok);
    CHECK(room.waiting->GetConfig().game_map_path == "data/maps/pvp_altar.tmj");
}

TEST(MobPvpControllerOwnsItsAllowedMapCatalog)
{
    RoomFixture room(world_controller_keys::mob_pvp);
    const auto schema = room.waiting->BuildConfigSchemaJson();
    CHECK(schema.find("data/maps/pvp_altar.tmj") != std::string::npos);
    CHECK(schema.find("data/maps/test.tmj") != std::string::npos);
    CHECK(schema.find("data/maps/garden.tmj") == std::string::npos);
    const auto before = room.waiting->GetConfig().game_map_path;
    CHECK(!room.Apply(*room.owner, {{"room.map", "data/maps/garden.tmj", false}}).ok);
    CHECK(room.waiting->GetConfig().game_map_path == before);
    CHECK(room.Apply(*room.owner, {{"room.controller", "open", false}, {"room.map", "data/maps/garden.tmj", false}}).ok);
    CHECK(room.Apply(*room.owner, {{"room.controller", "mob_pvp", false}}).ok);
    CHECK(room.waiting->GetConfig().game_map_path == "data/maps/pvp_altar.tmj");
}

TEST(MobPvpEntriesPreserveLongPlayerNames)
{
    std::vector<SMobPvpEntry> entries{{std::string(64, 'a'), 2, EMobType::Hornet, ERarity::Primordial, 999999.f, 999999.f}};
    std::vector<SMobPvpEntry> restored; std::string error;
    CHECK(ParseMobPvpEntries(SerializeMobPvpEntries(entries), restored, error));
    CHECK(restored.size() == 1);
    if (!restored.empty()) CHECK(restored[0].player == entries[0].player && restored[0].x == entries[0].x);
}

TEST(MobPvpConfigSchemaExposesEntriesCollection)
{
    RoomFixture room(world_controller_keys::mob_pvp);
    if (!room.waiting) return;
    const std::string schema = room.waiting->BuildConfigSchemaJson();
    json_error_t parse_error{};
    std::unique_ptr<json_t, decltype(&json_delete)> document(
        json_loadb(schema.data(), schema.size(), 0, &parse_error), json_delete);
    CHECK(document != nullptr);
    if (!document) return;
    const json_t* collection_fields = json_object_get(
        json_array_get(json_object_get(document.get(), "collections"), 0), "fields");
    CHECK(json_array_size(collection_fields) == 6);
    for (const std::size_t index : {2u, 3u})
    {
        const json_t* options = json_object_get(json_array_get(collection_fields, index), "options");
        CHECK(json_is_array(options));
        CHECK(json_array_size(options) > 1);
    }
    CHECK(schema.find("\"controller\":\"world_controller.mob_pvp\"") != std::string::npos);
    CHECK(schema.find("\"collections\":[{\"path\":\"controller.entries\"") != std::string::npos);
    CHECK(schema.find("\"maxItems\":32") != std::string::npos);
    CHECK(schema.find("\"source\":\"players\"") != std::string::npos);
    // 生成选项来自共享的生成分级：默认花朵与内部体节不得出现。
    CHECK(schema.find("\"value\":\"Beetle\"") != std::string::npos);
    CHECK(schema.find("\"value\":\"PlayerFlower\"") == std::string::npos);
    CHECK(schema.find("\"value\":\"NormalFlower\"") == std::string::npos);
    CHECK(schema.find("\"value\":\"centipede_body\"") == std::string::npos);
    CHECK(schema.find("\"value\":\"Expensive\"") == std::string::npos);
    // 其它玩法不声明集合。
    RoomFixture pvp_room;
    CHECK(pvp_room.waiting->BuildConfigSchemaJson().find("\"collections\":[]") != std::string::npos);
}

TEST(MobPvpEntriesAreAtomicAndBoundedByMaxMobs)
{
    RoomFixture room(world_controller_keys::mob_pvp);
    if (!room.waiting) return;
    CHECK(room.Apply(*room.owner, {{"controller.max_mobs", "4", false}}).ok);

    const std::string entries =
        R"([{"player":"guest","team":2,"mob":"Beetle","rarity":"Super","x":400,"y":300},)"
        R"({"player":"","team":1,"mob":"Hornet","rarity":"Rare","x":600,"y":500}])";
    const auto applied = room.Apply(*room.owner, {{"controller.entries", entries, false}});
    CHECK(applied.ok);
    const std::string stored = room.waiting->GetConfig().game_controller_params.Get("entries");
    CHECK(stored.find("\"player\":\"guest\"") != std::string::npos);
    CHECK(stored.find("\"team\":2") != std::string::npos);
    CHECK(stored.find("\"mob\":\"Hornet\"") != std::string::npos);

    // 状态下发规范 JSON 与动态玩家名单；名单来自玩家所在世界，这里没有世界所以为空。
    const std::string state = room.waiting->BuildConfigStateJson(room.owner.get());
    CHECK(state.find("\"controller.entries\"") != std::string::npos);
    CHECK(state.find("\"players\":[]") != std::string::npos);

    // 不可生成的类型整表拒绝，之前的条目保持不变。
    const std::string bad =
        R"([{"player":"","team":1,"mob":"PlayerFlower","rarity":"Common","x":10,"y":10}])";
    const auto rejected = room.Apply(*room.owner, {{"controller.entries", bad, false}});
    CHECK(!rejected.ok);
    if (!rejected.errors.empty()) CHECK(rejected.errors.front().path == "controller.entries");
    CHECK(room.waiting->GetConfig().game_controller_params.Get("entries") == stored);

    // Expensive 是生成时统一附加的标记，实际品质不能填 Expensive。
    const std::string expensive =
        R"([{"player":"","team":1,"mob":"Beetle","rarity":"Expensive","x":10,"y":10}])";
    CHECK(!room.Apply(*room.owner, {{"controller.entries", expensive, false}}).ok);

    // 直接提交超过总上限的生成表会被跨字段校验拒绝；当前配置保持不变。
    CHECK(room.Apply(*room.owner, {{"controller.entries", "", true}}).ok);
    CHECK(room.Apply(*room.owner, {{"controller.max_mobs", "1", false}}).ok);
    const auto too_many = room.Apply(*room.owner, {{"controller.entries", entries, false}});
    CHECK(!too_many.ok);
    if (!too_many.errors.empty()) CHECK(too_many.errors.front().code == SConfigErrorCode::InvalidCombination);
    CHECK(room.waiting->GetConfig().game_controller_params.Get("entries").empty());

    // 切走玩法后生成表被清理，不会残留到新控制器。
    CHECK(room.Apply(*room.owner, {{"controller.max_mobs", "4", false}}).ok);
    CHECK(room.Apply(*room.owner, {{"controller.entries", entries, false}}).ok);
    CHECK(room.Apply(*room.owner, {{"room.controller", "pvp", false}}).ok);
    CHECK(room.waiting->GetConfig().game_controller_params.Get("entries").empty());
}

TEST(MobPvpSpawnsEntriesThenFillsToTheTotalCount)
{
    std::string error;
    CHECK(RegisterMobs(error));
    CControllerParams params;
    params.Set("max_mobs", "4");
    params.Set("entries",
               R"([{"player":"","team":2,"mob":"Beetle","rarity":"Super","x":400,"y":300},)"
               R"({"player":"","team":1,"mob":"Hornet","rarity":"Rare","x":600,"y":500}])");
    CGameWorld world("data/maps/test.tmj", 9);
    auto controller = std::make_unique<CMobPvpController>(params);
    auto* rules = controller.get();
    CHECK(world.SetController(std::move(controller)));
    world.Tick(0.05f);
    CHECK(rules->MaxMobs() == 4);
    // 显式条目拿到固定身体句柄，随机填充不会影响这两项。
    const auto& bodies = rules->Bodies();
    CHECK(bodies.size() == 2);
    auto* beetle = dynamic_cast<CMobBase*>(world.ResolveEntity(bodies[0]));
    auto* hornet = dynamic_cast<CMobBase*>(world.ResolveEntity(bodies[1]));
    CHECK(beetle && beetle->GetMobType() == EMobType::Beetle);
    CHECK(hornet && hornet->GetMobType() == EMobType::Hornet);
    if (beetle)
    {
        CHECK(beetle->GetRarity() == ERarity::Super);
        CHECK(beetle->IsExpensive());
        CHECK(beetle->Team() == 2);
    }
    if (hornet)
    {
        CHECK(hornet->GetRarity() == ERarity::Rare);
        CHECK(hornet->Team() == 1);
    }

    int total = 0, expensive = 0;
    world.ForEachEntity([&](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob) return;
        ++total;
        if (mob->IsExpensive()) ++expensive;
    });
    // 随机填充类型可能带体节，因此总数以“至少生成 max_mobs 个 Expensive 生物”为准。
    CHECK(total >= 4);
    CHECK(expensive >= 4);
}

