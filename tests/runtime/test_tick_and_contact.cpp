#include "support/server_fixture.h"
#include "Engine/map_tools.h"

using namespace runtime_test;

TEST(OrderedTickConsumesInputBeforeWorldAndPublishesCommittedPositions)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::ClearTestWalls(world);
    // An isolated loopback pair exercises the actual receive/send stages;
    // no game server listener, auth service or real account database starts.
    sf::TcpListener listener;
    CHECK(listener.listen(0, sf::IpAddress::LocalHost) == sf::Socket::Status::Done);
    sf::TcpSocket client, accepted;
    CHECK(client.connect(sf::IpAddress::LocalHost, listener.getLocalPort(), sf::seconds(2.f)) == sf::Socket::Status::Done);
    CHECK(listener.accept(accepted) == sf::Socket::Status::Done);
    accepted.setBlocking(false);
    auto player = std::make_unique<CPlayer>(std::move(accepted), 1, "runtime-player");
    player->Authenticate("runtime-player");
    player->SetVersionVerified(true); // This fixture starts after authentication.
    auto* flower = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    CHECK(flower != nullptr); if (!flower) return;
    player->SetOwnedEntity(flower); CPlayer* raw = player.get();
    CHECK(fixture.server.GetNetworkModule()->InsertRestoredPlayer(std::move(player)));
    // The legacy wire axes are intentionally transposed by both clients and
    // the controller. wire move_y drives world X.
    ClientOperate input; input.type = ClientOperate::Type::Input; input.move_x = 0; input.move_y = 127;
    ClientOperate attack; attack.type = ClientOperate::Type::Chores; attack.is_attacking = true;
    std::array<std::uint8_t, 8> request{};
    size_t length = ClientOperate::pack(input, request.data());
    length += ClientOperate::pack(attack, request.data() + length);
    CHECK(client.send(request.data(), length) == sf::Socket::Status::Done);
    client.setBlocking(false);
    sf::SocketSelector ready; ready.add(raw->GetSocket()); CHECK(ready.wait(sf::seconds(2.f)));
    struct SIntervalRestore { float old = game_config::network_snapshot_interval;
        ~SIntervalRestore() { game_config::network_snapshot_interval = old; } } restore;
    game_config::network_snapshot_interval = 0.f;
    const float before = flower->Pos().x;
    const auto flower_ref = flower->GetHandle();
    fixture.TickModules(0.05f);
    CHECK(world.ResolveEntity(flower_ref) == flower); if (world.ResolveEntity(flower_ref) != flower) return;
    CHECK(flower->IsAttacking() && flower->Pos().x > before);
    sf::SocketSelector output; output.add(client); CHECK(output.wait(sf::seconds(2.f)));
    std::vector<std::uint8_t> received;
    std::array<std::uint8_t, 65536> buffer{};
    size_t count = 0;
    while (client.receive(buffer.data(), buffer.size(), count) == sf::Socket::Status::Done)
        received.insert(received.end(), buffer.begin(), buffer.begin() + count);
    bool found = false;
    for (size_t offset = 0; offset + 2 <= received.size();)
    {
        const size_t size = received[offset] | (size_t(received[offset + 1]) << 8);
        CHECK(size > 0 && offset + 2 + size <= received.size());
        if (!size || offset + 2 + size > received.size()) break;
        const auto message = ServerMessage::parse(received.data() + offset + 2, size);
        if (message.type == ServerMessage::Type::Snapshot)
            for (const auto& entity : message.entities)
                if (entity.entity_id == static_cast<net_entity_id>(flower->Id()))
                { found = true; CHECK_NEAR(entity.pos.x, flower->Pos().x, 0.001f); }
        offset += size + 2;
    }
    CHECK(found);
}

TEST(OrderedTickDefersNewWorldParticipationUntilNextFrame)
{
    class CCounter final : public IGameController
    {
      public:
        explicit CCounter(int& count) : counter(count) {}
        int& counter;
        void OnTick(CGameWorld&, float) override { ++counter; }
        std::string_view SnapshotKey() const override { return "test.new_world_counter"; }
    };
    class CCreator final : public IGameController
    {
      public:
        IWorldModule& worlds; CGameWorld*& created; int& count;
        CCreator(IWorldModule& w, CGameWorld*& c, int& n) : worlds(w), created(c), count(n) {}
        void OnTick(CGameWorld&, float) override
        {
            if (created) return;
            created = worlds.CreateWorld("data/maps/test.tmj", world_controller_keys::open);
            CHECK(created != nullptr); if (!created) return;
            created->SetController(std::make_unique<CCounter>(count));
        }
        std::string_view SnapshotKey() const override { return "test.world_creator"; }
    };
    CServerTestAccess fixture;
    auto* worlds = fixture.server.GetWorldModule();
    int count = 0; CGameWorld* created = nullptr;
    fixture.World().SetController(std::make_unique<CCreator>(*worlds, created, count));
    worlds->Tick(0.05f); CHECK(created && count == 0);
    worlds->Tick(0.05f); CHECK(count == 1);
}

TEST(OrderedTickPoisonUsesOnlyItsRemainingLifetime)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 311); world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* mob = Spawn(world, EMobType::Bee); mob->Health() = 1000.f;
    auto poison = std::make_unique<CPoisonState>(mob, 0.01f, 100.f, ERarity::Common, nullptr);
    auto* first = poison.get(); mob->AddState(std::move(poison));
    first->Tick(0.05f);
    CHECK_NEAR(mob->Health(), 999.f, 0.001f); CHECK_NEAR(first->m_timer, 0.f, 0.00001f);
    mob->RemoveState(first);
    poison = std::make_unique<CPoisonState>(mob, endless, 100.f, ERarity::Common, nullptr);
    auto* permanent = poison.get(); mob->AddState(std::move(poison));
    permanent->Tick(0.05f);
    CHECK_NEAR(mob->Health(), 994.f, 0.001f); CHECK(permanent->m_timer == endless);
}

TEST(OrderedTickContactAttacksAreCapturedBeforeEitherDamageCallback)
{
    class CCounterHit final : public CMob<SMobStats>
    {
      public:
        explicit CCounterHit(CGameWorld& world) : CMob(&world, {2000, 2000}, 30.f, EMobType::Bee, ERarity::Common, SMobStats{})
        { m_base_stats.damage = m_final_stats.damage = 100.f; Health() = 1.f; TickMode() = EEntityTickMode::Always; }
        void OnTickActions(float) override {}
        void OnTakeDamage(float damage, CEntity* source, EDamageType type) override
        {
            m_base_stats.damage = m_final_stats.damage = 0.f;
            CMob<SMobStats>::OnTakeDamage(damage, source, type);
        }
    };
    Session();
    CGameWorld world("data/maps/test.tmj", 312); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    auto* first = world.InsertEntity(std::make_unique<CCounterHit>(world));
    auto* second = world.InsertEntity(std::make_unique<CCounterHit>(world));
    const auto first_ref = first->GetHandle(), second_ref = second->GetHandle();
    world.Tick(0.05f);
    CHECK(world.ResolveEntity(first_ref) == nullptr && world.ResolveEntity(second_ref) == nullptr);
}

TEST(SourcedSlotBansDoNotReleaseOtherStatesOrModePolicy)
{
    CServerTestAccess fixture;
    auto* flower = dynamic_cast<CFlower*>(fixture.Player(fixture.World())->GetEntity());
    CHECK(flower != nullptr); if (!flower) return;
    { CBanSlotState unattached(flower, 1.f, 0, ERarity::Common); CHECK(!flower->GetSlots()[0].IsBanned()); }
    auto a = std::make_unique<CBanSlotState>(flower, 1.f, 0, ERarity::Common); auto* first = a.get();
    auto b = std::make_unique<CBanSlotState>(flower, 3.f, 0, ERarity::Common); auto* second = b.get();
    flower->AddState(std::move(a)); flower->AddState(std::move(b));
    CHECK(flower->GetSlots()[0].IsBanned());
    CHECK(flower->RemoveState(first)); CHECK(flower->GetSlots()[0].IsBanned());
    flower->SetBanned(true, 0);
    CHECK(flower->RemoveState(second)); CHECK(flower->GetSlots()[0].IsBanned());
    flower->SetBanned(false, 0); CHECK(!flower->GetSlots()[0].IsBanned());
}

TEST(SourcedCorruptionRestoresCurrentBaseAfterLastSource)
{
    CServerTestAccess fixture;
    auto* bee = Spawn(fixture.World(), EMobType::Bee); bee->SetTeam(2);
    auto a = std::make_unique<CCorruptionState>(bee, 1.f, ERarity::Common); auto* first = a.get();
    auto b = std::make_unique<CCorruptionState>(bee, 3.f, ERarity::Common); auto* second = b.get();
    bee->AddState(std::move(a)); bee->AddState(std::move(b)); CHECK(bee->Team() == 0);
    bee->RemoveState(first); CHECK(bee->Team() == 0);
    bee->SetTeam(7); CHECK(bee->Team() == 0 && bee->BaseTeam() == 7);
    bee->RemoveState(second); CHECK(bee->Team() == 7);
}

TEST(SourcedDiggingOnlyReloadsAfterLastSuppressionEnds)
{
    CServerTestAccess fixture;
    auto* flower = dynamic_cast<CFlower*>(fixture.Player(fixture.World())->GetEntity());
    CHECK(flower != nullptr); if (!flower) return;
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Common);
    auto a = std::make_unique<CDiggingState>(flower, 1.f, ERarity::Common); auto* first = a.get();
    auto b = std::make_unique<CDiggingState>(flower, 3.f, ERarity::Common); auto* second = b.get();
    flower->AddState(std::move(a)); flower->AddState(std::move(b)); flower->RefreshPetalSuppression();
    const auto suspended_timers = flower->GetSlots()[0].m_reload_timers;
    flower->RemoveState(first);
    CHECK(flower->ArePetalsSuppressed() && flower->HasPendingPetalReload());
    CHECK(flower->GetSlots()[0].m_reload_timers == suspended_timers);
    flower->RemoveState(second);
    CHECK(!flower->ArePetalsSuppressed() && !flower->HasPendingPetalReload());
    CHECK(flower->GetSlots()[0].m_reload_timers == flower->GetSlots()[0].m_reload_durations);
}

TEST(SourcedEffectsRestoreAuthoredPolicySeparatelyFromRuntimeStates)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* flower = dynamic_cast<CFlower*>(fixture.Player(world)->GetEntity());
    CHECK(flower != nullptr); if (!flower) return;
    const auto ref = flower->GetHandle();
    flower->SetTeam(2);
    flower->AddState(std::make_unique<CCorruptionState>(flower, 3.f, ERarity::Common));
    flower->AddState(std::make_unique<CNullificationState>(flower, 3.f, ERarity::Common));
    flower->SetTeam(7);
    flower->AddState(std::make_unique<CBanSlotState>(flower, 3.f, 0, ERarity::Common));
    flower->SetBanned(true, 1);
    flower->AddState(std::make_unique<CBanSlotState>(flower, 3.f, 1, ERarity::Common));
    const auto path = Session().directory / "sourced-effects.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    flower = dynamic_cast<CFlower*>(world.ResolveEntity(ref));
    CHECK(flower != nullptr); if (!flower) return;
    CHECK(flower->Team() == 0 && flower->BaseTeam() == 7);
    CHECK(flower->FindFirstState<CCorruptionState>() && !flower->FindFirstState<CCorruptionState>()->IsRuleManaged());
    CHECK(flower->FindFirstState<CNullificationState>() && !flower->FindFirstState<CNullificationState>()->IsRuleManaged());
    for (auto* state : flower->FindStates<CBanSlotState>()) flower->RemoveState(state);
    CHECK(!flower->GetSlots()[0].IsBanned() && flower->GetSlots()[1].IsBanned());
    for (auto* state : flower->FindStates<CCorruptionState>()) flower->RemoveState(state);
    CHECK(flower->Team() == 7);
}

TEST(ArchitectureBodylessSessionsKeepRoomRulesAndManualRespawnDestination)
{
    CServerTestAccess fixture;
    auto* worlds = fixture.server.GetWorldModule();
    auto* room = worlds->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::open, 7801);
    CHECK(room != nullptr); if (!room) return;
    auto* player = fixture.Player(*room);
    player->GetEntity()->MarkForDestroy(); room->FlushEntityRemovals();
    CHECK(!player->GetEntity() && player->GetWorld() == room);
    CHECK(room->Players().size() == 1 && room->GetPlayerCount() == 1);
    const auto room_id = room->GetId();
    worlds->Tick(game_config::room_idle_destroy_seconds + 1.f);
    CHECK(worlds->FindWorldById(room_id) == room);
    if (worlds->FindWorldById(room_id) != room) return;
    room->SetController(CreateWorldController(world_controller_keys::waiting));
    const auto secondary_before = CAccountDataStore::GetSecondarySlots(player->GetProgressAccountName());
    CAccountDataStore::AddItem(player->GetProgressAccountName(), static_cast<uint8_t>(EPetalType::Basic),
        static_cast<uint8_t>(ERarity::Common), 1);
    SSlotInput equip;
    equip.slot_index = 0; equip.petal_type = static_cast<uint8_t>(EPetalType::Basic);
    equip.rarity = static_cast<uint8_t>(ERarity::Common);
    CServerTestAccess::SendSecondary(fixture, *player, equip);
    CHECK(CAccountDataStore::GetSecondarySlots(player->GetProgressAccountName()) == secondary_before);
    CAccountDataStore::TakeItem(player->GetProgressAccountName(), equip.petal_type, equip.rarity, 1);
    room->SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(player->HasIsolatedProgress());
    CServerTestAccess::SendRespawn(fixture, *player);
    CHECK(player->GetEntity() && player->GetEntity()->GameWorld() == room);
    CHECK(player->HasIsolatedProgress());
}

TEST(ArchitectureSameWorldTeleportOnlyAppliesDestinationEnvironment)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    flower->Pos() = {1900, 1000}; flower->SynchronizeEnvironment();
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    auto& slot = flower->GetSlots()[0]; slot.SpawnCopy(0, flower);
    auto* original_petal = slot.m_p_petals[0]; CHECK(original_petal != nullptr);
    CHECK(world.TransferPlayerEntityToWorld(*player, world, florrbt::Vector2f{2200, 1000}));
    flower->SynchronizeEnvironmentAfterDisplacement();
    CHECK(!flower->IsInShortcut() && slot.m_p_petals[0] == original_petal);
    CHECK(!original_petal->IsMarkedForDes());
    CHECK(world.TransferPlayerEntityToWorld(*player, world, florrbt::Vector2f{2050, 1000}));
    CHECK(flower->IsInShortcut() && flower->ArePetalsSuppressed() && slot.m_p_petals[0] == nullptr);
    CHECK(world.TransferPlayerEntityToWorld(*player, world, florrbt::Vector2f{2200, 1000}));
    CHECK(!flower->IsInShortcut() && slot.m_reload_timers[0] > 0.f);
    const auto timers = slot.m_reload_timers;
    flower->SynchronizeEnvironmentAfterDisplacement(); CHECK(slot.m_reload_timers == timers);
}

TEST(ArchitectureEouMatchAnnouncementsStayInTheirWorld)
{
    CServerTestAccess fixture;
    auto* outside = fixture.Player(fixture.World(), 1);
    auto* room = fixture.server.GetWorldModule()->CreateWorld("data/maps/eou_small.tmj", world_controller_keys::ant_kingdom);
    CHECK(room != nullptr); if (!room) return;
    auto* inside = fixture.Player(*room, 2);
    auto* controller = dynamic_cast<CAntKingdomController*>(room->GetController());
    CHECK(controller != nullptr); if (!controller) return;
    controller->OnPlayerArrivalCommitted(*room, *inside);
    auto* team = controller->FindTeam(controller->PlayerTeam(inside->GetId()));
    CHECK(team != nullptr); if (!team) return;
    const auto queen_ref = team->Queen();
    auto* queen = room->GetEntity(queen_ref.id, queen_ref.generation);
    CHECK(queen != nullptr); if (!queen) return;
    outside->m_send_buffer.clear(); outside->m_send_offset = 0;
    inside->m_send_buffer.clear(); inside->m_send_offset = 0;
    queen->Health() = 0.f; queen->MarkForDestroy(EEntityRemovalReason::Defeated);
    room->FlushEntityRemovals();
    const auto has_announcement = [](const auto& messages) {
        return std::any_of(messages.begin(), messages.end(), [](const auto& message) {
            return message.type == ServerMessage::Type::Chat && message.chat.message.find("has fallen") != std::string::npos;
        });
    };
    CHECK(has_announcement(CServerTestAccess::QueuedMessages(*inside)));
    CHECK(!has_announcement(CServerTestAccess::QueuedMessages(*outside)));
}

TEST(ArchitectureSquadSurvivesRetainedReconnectAndAvatarReplacement)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); world.ConfigureExtensions({true, false, false});
    auto* first = fixture.Player(world, 1);
    auto* second = fixture.Player(world, 2);
    auto* squads = fixture.server.Extensions().Globals().Find<CPartyExtension>();
    CHECK(squads != nullptr); if (!squads) return;
    CHECK(squads->Invite(*first, *second)); CHECK(squads->Accept(*second, *first));
    CHECK(squads->Members(*first).size() == 2);
    second->DetachSocket(); fixture.server.Extensions().RefreshAllWorlds();
    CHECK(squads->Members(*first).size() == 2);
    second->GetEntity()->MarkForDestroy(); world.FlushEntityRemovals();
    fixture.server.Extensions().RefreshAllWorlds();
    CHECK(!second->GetEntity() && squads->Members(*first).size() == 2);
    second->AttachSocket(sf::TcpSocket{});
    CPlayerLifecycleService lifecycle;
    CHECK(lifecycle.SpawnPlayer(*second, world, EPlayerSpawnReason::Respawn));
    fixture.server.Extensions().RefreshAllWorlds();
    CHECK(squads->Members(*first).size() == 2);
    CHECK(fixture.server.GetNetworkModule()->KickPlayer(second->GetId(), "offline fixture cleanup"));
    fixture.server.Extensions().RefreshAllWorlds();
    CHECK(squads->Members(*first).size() == 1);
}

TEST(ArchitectureInternalProgressNamesCannotRegisterOrAuthenticate)
{
    Session();
    SAccountAuthWork work;
    std::string error;
    CHECK(!CAccountDataStore::PrepareAuthentication("@sandbox:public", "test-password", "", "127.0.0.1", true, work, &error));
    CHECK(!CAccountDataStore::CommitRegistration("@sandbox:public", "offline-fixture-hash", "", "127.0.0.1", &error));
    const std::string temporary = "@sandbox:architecture-auth-boundary";
    CHECK(CAccountDataStore::SandboxCloneAccount(temporary, "runtime-player"));
    // Even a matching trusted IP must never authenticate a progress-store key.
    CHECK(!CAccountDataStore::PrepareAuthentication(temporary, "", "", "127.0.0.1", false, work, &error));
    CHECK(work.account_name.empty());
    CAccountDataStore::RemoveSandboxAccount(temporary);
}

TEST(ArchitectureTilesetCollectionsAndMixedSourcesLoadWithoutMissingWalls)
{
    for (const auto* name : {"garden", "garden_walltest", "ant_hel", "eou_small", "test", "waiting_room",
                             "pvp_altar", "ocean", "termite_mound"})
    {
        const auto map = LoadMapFromTmj(std::string("data/maps/") + name + ".tmj");
        CHECK(map && map->width > 0 && map->height > 0);
    }
    if (std::filesystem::exists("data/maps/ctf_verge.tmj"))
    {
        const auto map = LoadMapFromTmj("data/maps/ctf_verge.tmj");
        CHECK(map && map->width > 0 && map->height > 0);
    }
    std::string error;
    auto root = LoadJsonFile("data/maps/test.tmj", error);
    CHECK(root != nullptr); if (!root) return;
    auto tilesets = MakeJsonArray();
    CJsonOwner embedded(json_loads(R"({"firstgid":1,"columns":0,"name":"inline","tilecount":1,
        "tilewidth":256,"tileheight":256,"tiles":[{"id":0,"image":"unused.svg",
        "imagewidth":256,"imageheight":256,"objectgroup":{"draworder":"index","name":"",
        "opacity":1,"type":"objectgroup","visible":true,"objects":[{"id":1,"name":"","type":"",
        "visible":true,"x":0,"y":0,"width":256,"height":256,"rotation":0}]}}]})", 0, nullptr));
    CHECK(embedded != nullptr); if (!embedded) return;
    CHECK(AppendJson(tilesets.get(), embedded.release()));
    const auto external = std::filesystem::absolute("data/tiles/tileset.tsj").generic_string();
    CHECK(AppendJson(tilesets.get(), json_pack("{s:i,s:s}", "firstgid", 145, "source", external.c_str())));
    json_object_set_new(root.get(), "tilesets", tilesets.release());
    json_t* layers = json_object_get(root.get(), "layers");
    bool first = true;
    for (size_t i = 0; i < json_array_size(layers); ++i)
    {
        json_t* layer = json_array_get(layers, i);
        if (CSnapshotReader(layer).String("type") != "tilelayer") continue;
        const size_t count = json_array_size(json_object_get(layer, "data"));
        auto data = MakeJsonArray();
        for (size_t j = 0; j < count; ++j)
            CHECK(AppendJson(data.get(), json_integer(first && j == 0 ? 1 : first && j == 1 ? 169 : 0)));
        json_object_set_new(layer, "data", data.release()); first = false;
    }
    const auto path = Session().directory / "mixed-tilesets.tmj";
    CHECK(WriteJsonAtomically(path, root.get(), error));
    const auto map = LoadMapFromTmj(path.string());
    CHECK(map != nullptr); if (!map) return;
    CHECK(map->walls.size() == 2); // one inline + one external, each emitted exactly once
}

TEST(ArchitectureAccountSaveRetriesWithoutAnotherGameplayMutation)
{
    const auto directory = Session().directory;
    std::string error;
    CHECK(CAccountDataStore::Flush(&error));
    const auto path = directory / "accounts.json", blocked_temp = directory / "accounts.json.tmp";
    std::filesystem::create_directory(blocked_temp); // block only the fixture's temporary output
    const int original_points = CAccountDataStore::GetTalentPoints("runtime-player");
    int points = original_points + 7;
    CAccountDataStore::SetTalentPoints("runtime-player", points);
    CHECK(!CAccountDataStore::Flush(&error));
    CHECK(!error.empty());
    points += 5;
    CAccountDataStore::SetTalentPoints("runtime-player", points);
    CHECK(!CAccountDataStore::Flush(&error)); // a newer generation must supersede the failed one
    const auto generation = CAccountDataStore::CurrentSaveFence();
    std::filesystem::remove(blocked_temp);
    // Poll the read-only durable fence rather than repeatedly opening the
    // destination file. Windows readers can deny atomic replacement while
    // JSON parsing holds that file open, perturbing the retry being tested.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!CAccountDataStore::IsSaveCommitted(generation) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(CAccountDataStore::IsSaveCommitted(generation));
    bool persisted = false;
    const auto json = CJsonValue::LoadFromFile(path);
    if (json)
        if (const auto* accounts = json->Find("accounts"); accounts && accounts->IsArray())
            for (const auto& account : accounts->AsArray())
                if (const auto* name = account.Find("name"); name && name->AsString() == "runtime-player")
                    if (const auto* value = account.Find("talent_points")) persisted = value->AsInt() == points;
    CHECK(persisted); // no Save/Flush/new mutation after repairing the filesystem
    CAccountDataStore::SetTalentPoints("runtime-player", original_points);
    CHECK(CAccountDataStore::Flush(&error));
}

TEST(ShortcutQuarterTileGeometryAndCoverAreClassifiedAtLoad)
{
    const auto map = LoadMapFromTmj("data/maps/garden.tmj");
    CHECK(map != nullptr); if (!map) return;
    size_t expected = 0, actual = 0;
    for (const auto& layer : map->tile_layers)
        if (layer.role == EMapLayerRole::Shortcut)
            expected += std::count_if(layer.tiles.begin(), layer.tiles.end(), [](int gid) { return gid != 0; });
    for (const auto& wall : map->walls)
    {
        if (wall.category != EWallQuery::Shortcut) continue;
        ++actual;
        float twice_area = 0.f;
        for (size_t i = 0; i < wall.vertices.size(); ++i)
        {
            const auto a = wall.vertices[i], b = wall.vertices[(i + 1) % wall.vertices.size()];
            CHECK(std::fmod(a.x, 256.f) == 0.f && std::fmod(a.y, 256.f) == 0.f);
            twice_area += a.x * b.y - a.y * b.x;
        }
        const float quarter_count = std::abs(twice_area) / (2.f * 256.f * 256.f);
        CHECK(quarter_count >= 1.f && quarter_count <= 3.f);
    }
    CHECK(expected > 0 && actual == expected);
}

TEST(ShortcutOnlyIgnoresItsOwnWallsForPlayerControlledMobs)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 301);
    world.ClearEntitiesForRestore();
    CServerTestAccess::SetShortcutTestTerrain(world);
    auto* player_mob = Spawn(world, EMobType::Bee);
    auto* ai_mob = Spawn(world, EMobType::Bee);
    player_mob->SetController(std::make_unique<CPlayerController>());
    CHECK(world.CircleBlockedByWall({2050, 1000}, 10));
    CHECK(!world.CircleBlockedByWall({2050, 1000}, 10, player_mob->WallCollisionMask()));
    CHECK(world.CircleBlockedByWall({2450, 1000}, 10, player_mob->WallCollisionMask()));
    for (auto* mob : {player_mob, ai_mob})
    {
        mob->PrevPos() = {1900, 1000}; mob->Pos() = {2050, 1000};
        CServerTestAccess::ResolveTestWalls(world, *mob);
    }
    CHECK(player_mob->Pos().x == 2050.f);
    CHECK(ai_mob->Pos().x < 2000.f);
    player_mob->SynchronizeEnvironment();
    CHECK(player_mob->IsInShortcut());
    player_mob->PrevPos() = {2300, 1000}; player_mob->Pos() = {2450, 1000};
    CServerTestAccess::ResolveTestWalls(world, *player_mob);
    CHECK(player_mob->Pos().x < 2400.f);
}

TEST(ShortcutSuspendsStatContributionsAndPetalsButPreservesStatesAndTalents)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    CHECK(flower != nullptr); if (!flower) return;
    flower->RebuildFinalStats();
    const auto baseline = *flower->GetFinalStats();
    player->RestoreTalentPoints(1000);
    CHECK(player->AddTalent(ETalentId::FlowerHealth, ERarity::Common));
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    flower->LoadPetalSlot(1, FindPetalPrototype(ToPetalType(EModPetalType::MagicLeaf)), ERarity::Common);
    auto& slot = flower->GetSlots()[0];
    slot.SpawnCopy(0, flower); flower->RebuildFinalStats();
    CHECK(slot.m_p_petals[0] != nullptr);
    CHECK(flower->GetFinalStats()->health_regen > baseline.health_regen);
    CHECK(flower->GetFinalStats()->max_health > baseline.max_health);
    CHECK(flower->GetMaxMana() > baseline.max_mana);
    flower->Mana() = flower->GetMaxMana();
    const auto talent_count = player->GetTalents().size(), slot_count = flower->GetSlots().size();
    flower->Pos() = {2050, 1000}; flower->SynchronizeEnvironment();
    CHECK(flower->IsInShortcut() && flower->ArePetalsSuppressed());
    CHECK(slot.m_p_petals[0] == nullptr);
    CHECK(flower->GetFinalStats()->health_regen == baseline.health_regen);
    CHECK(flower->GetFinalStats()->max_health == baseline.max_health);
    CHECK(flower->GetMaxMana() == baseline.max_mana && flower->Mana() <= baseline.max_mana);
    CHECK(player->GetTalents().size() == talent_count && flower->GetSlots().size() == slot_count);
    const auto timers = slot.m_reload_timers;
    const float mana = flower->Mana();
    slot.Tick(10.f, flower); slot.SpawnCopy(0, flower);
    CHECK(slot.m_reload_timers == timers && slot.m_p_petals[0] == nullptr && flower->Mana() == mana);
    CHECK(flower->HasState<CInvincibleState>()); // Spawn protection is a state, not a stat modifier.
    flower->RemoveState(flower->FindFirstState<CInvincibleState>());
    flower->AddState(std::make_unique<CPoisonState>(flower, 1.f, 5.f, ERarity::Common, nullptr));
    flower->AddState(std::make_unique<CPulseState>(flower, 1.f, ERarity::Common));
    const float health = flower->Health(); flower->TickStates(0.2f);
    CHECK(std::abs(flower->Health() - (health - 1.f)) < 0.001f);
    CHECK(std::abs(flower->FindFirstState<CPoisonState>()->m_timer - 0.8f) < 0.001f);
    CHECK(GetPulseMovementMultiplier(flower) > 1.f);
    CSnapshotService service;
    CHECK((service.BuildEntitySnap(*flower, *flower).flags & static_cast<uint16_t>(ServerEntityFlag::Shortcut)) != 0);
    flower->Pos() = {2200, 1000}; flower->SynchronizeEnvironment();
    CHECK(!flower->IsInShortcut() && !flower->ArePetalsSuppressed());
    CHECK(slot.m_reload_timers[0] == slot.m_reload_durations[0] && slot.m_reload_timers[0] > 0.f);
    flower->RebuildFinalStats();
    CHECK(flower->GetFinalStats()->health_regen == baseline.health_regen); // Petal is still reloading.
    CHECK(flower->GetFinalStats()->max_health > baseline.max_health); // Talent resumes immediately.
    CHECK(flower->GetMaxMana() > baseline.max_mana && flower->Mana() == mana); // No free refill.
    slot.Tick(0.1f, flower); const auto remaining = slot.m_reload_timers;
    flower->SynchronizeEnvironment();
    CHECK(slot.m_reload_timers == remaining);
    slot.Tick(slot.m_reload_durations[0] + 0.1f, flower); flower->RebuildFinalStats();
    CHECK(flower->GetFinalStats()->health_regen > baseline.health_regen);
    CHECK((service.BuildEntitySnap(*flower, *flower).flags & static_cast<uint16_t>(ServerEntityFlag::Shortcut)) == 0);
}
