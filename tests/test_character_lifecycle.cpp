#include "test_framework.h"
#include "fixture_directory.h"
#include "Server/Game/gamecontext.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/player.h"
#include "Server/Game/entities/flower.h"
#include "Server/Game/entities/drop.h"
#include "Server/Game/entities/petals/petals_behavior.h"
#include "Server/Game/extensions/extension_runtime.h"
#include "Server/Game/systems/character_service.h"
#include "Server/Game/systems/player_lifecycle_service.h"
#include "Server/Game/systems/gameplay_events.h"
#include "Server/Game/systems/information_chain.h"
#include "Server/Game/controllers/world_controller_factory.h"
#include "Server/Game/gamecontrollers/opencontroller.h"
#include "Server/Persistence/account_store.h"
#include "Shared/tools.h"
#include <filesystem>

namespace
{
struct CCharacterFixture final : IPlayerDirectory, IPlayerUpdates, IWorldEffects, ISceneTransitions,
                                 IGameEventSink, IGameWorldResolver, IUniquePetalAccess, IChatDelivery, IPartyDelivery
{
    std::vector<std::unique_ptr<CPlayer>> players;
    std::vector<std::vector<florrbt::Vector2f>> information_paths;
    std::vector<std::uint8_t> information_styles;
    CExtensionRuntime extensions;
    CGameContext context{*this, *this, *this, *this, *this, *this, *this, extensions};
    CGameWorld garden{"data/maps/garden.tmj", 31};
    CGameWorld field{"data/maps/test.tmj", 72};
    CGameWorld transient{"data/maps/test.tmj", 99};
    CCharacterFixture()
    {
        std::string extension_error;
        CHECK(extensions.Init(*this, *this, *this, extension_error));
        for (auto* world : GetWorlds())
        {
            CHECK(world->GetMap());
            world->SetController(nullptr);
            world->ClearEntitiesForRestore();
            world->SetGameContext(&context);
        }
        field.SetPallidEnabled(true);
        auto* map = const_cast<FlorrBtMap*>(field.GetMap());
        if (map)
        {
            map->checkpoints.clear();
            FlorrBtMap::Checkpoint checkpoint{};
            checkpoint.id = 48001; checkpoint.level = 1; checkpoint.is_save = true;
            checkpoint.x = 1000.f; checkpoint.y = 1000.f; checkpoint.w = 200.f; checkpoint.h = 200.f;
            map->checkpoints.push_back(checkpoint);
        }
    }
    ~CCharacterFixture()
    {
        players.clear();
        for (auto* world : GetWorlds()) world->SetGameContext(nullptr);
    }
    CPlayer& Login()
    {
        auto player = std::make_unique<CPlayer>(sf::TcpSocket{}, 1, "character-fixture");
        player->Authenticate("character-fixture");
        players.push_back(std::move(player));
        return *players.back();
    }
    const std::vector<std::unique_ptr<CPlayer>>& GetPlayers() const override { return players; }
    CPlayer* FindPlayerById(std::uint32_t id) const override
    { for (const auto& p : players) if (p->GetId() == id) return p.get(); return nullptr; }
    bool QueueOwnerStateUpdate(CPlayer&) override { return true; }
    bool QueueInventoryUpdate(CPlayer&) override { return true; }
    void SendCodexDelta(CPlayer&, std::uint8_t, std::uint8_t, std::uint32_t) override {}
    bool QueueSkillResult(CPlayer&, ESkillRequestResult, std::uint8_t, std::uint8_t) override { return true; }
    void BroadcastLightningChain(CGameWorld&, const std::vector<florrbt::Vector2f>& path, std::uint8_t style) override
    { information_paths.push_back(path); information_styles.push_back(style); }
    void BroadcastTerrainDelta(CGameWorld&, std::uint8_t, std::uint16_t, std::uint16_t, std::uint32_t) override {}
    void BroadcastTerrainWallRemove(CGameWorld&, florrbt::Vector2f, florrbt::Vector2f) override {}
    void NotifyPlayerWorldChanged(CPlayer&) override {}
    void NotifyPlayerStateChanged(CPlayer&) override {}
    void NotifyPlayerRulesChanged(CPlayer&) override {}
    bool ShouldReportRarity(ERarity, int) const override { return false; }
    bool ReportMob(std::string_view, ERarity, std::string_view) override { return true; }
    bool ReportMobSpawn(CGameWorld&, std::string_view, ERarity, std::string_view) override { return true; }
    bool ReportPetal(std::string_view, ERarity, std::string_view, std::string_view) override { return true; }
    CGameWorld* FindWorldById(std::uint32_t id) const override
    { for (auto* w : GetWorlds()) if (w->GetId() == id) return w; return nullptr; }
    CGameWorld* GetMainWorld() const override { return const_cast<CGameWorld*>(&garden); }
    bool IsPersistentPublicWorld(const CGameWorld& world) const override
    { return &world == &garden || &world == &field; }
    std::vector<CGameWorld*> GetWorlds() const override
    { return {const_cast<CGameWorld*>(&garden), const_cast<CGameWorld*>(&field), const_cast<CGameWorld*>(&transient)}; }
    std::vector<CGameWorld*> FindWorldsByMapName(const std::string& name) const override
    { std::vector<CGameWorld*> result; for (auto* w : GetWorlds()) if (w->GetMapName() == name) result.push_back(w); return result; }
    CGameWorld* CreateRoomGameWorld(int) override { return nullptr; }
    std::uint64_t GetTick() const override { return 0; }
    bool IsUniquePetalOwned(EPetalType) const override { return false; }
    bool ClaimUniquePetal(CPlayer&, EPetalType) override { return false; }
    bool DeliverChat(CPlayer&, const SChatEntry&) override { return true; }
    bool DeliverParty(CPlayer&, const SPartyState&) override { return true; }
};

struct SCharacterStore
{
    test::FixtureDirectory fixture{"character-lifecycle"};
    std::filesystem::path path = fixture.path / "accounts.json";
    SCharacterStore()
    {
        game_config::account_backend = "json";
        std::string error;
        CHECK(RegisterPetals(error)); CHECK(RegisterMobs(error));
        CHECK(CAccountDataStore::ShutDown(&error));
        CHECK(CAccountDataStore::Load(path, &error));
        CHECK(CAccountDataStore::CommitRegistration("character-fixture", "offline-fixture", "", "127.0.0.1", &error));
    }
    ~SCharacterStore() { CAccountDataStore::ShutDown(); }
    void Reload()
    {
        std::string error;
        CHECK(CAccountDataStore::ShutDown(&error));
        CHECK(CAccountDataStore::Load(path, &error));
    }
};
}

TEST(InformationBurstEmitsMultipleSignedPathsFromFlowerCenter)
{
    SCharacterStore store;
    CCharacterFixture fixture;
    auto* origin = fixture.field.InsertEntity(CreateMob(EMobType::PlayerFlower, &fixture.field,
        {512.f, 512.f}, ERarity::Common));
    CHECK(origin != nullptr);
    if (!origin) return;
    for (const double budget : {4.0, -4.0})
    {
        auto& field = fixture.field.DetachmentField();
        std::string field_error;
        CHECK(field.RestoreSnapshot({}, field_error));
        CHECK(field.SetBackground(origin->Plane(), .5f));
        const auto previous_revision = field.FieldRevision();
        fixture.information_paths.clear();
        fixture.information_styles.clear();
        EmitInformationBurst(*origin, budget, ERarity::Common);
        CHECK(fixture.information_paths.size() >= 3 && fixture.information_paths.size() <= 8);
        for (std::size_t i = 0; i < fixture.information_paths.size(); ++i)
        {
            const auto& path = fixture.information_paths[i];
            CHECK(path.size() > 1);
            CHECK(path.front() == origin->Pos());
            CHECK(fixture.information_styles[i] == (budget > 0.0 ? 2 : 3));
            if (path.size() > 1)
            {
                CHECK_NEAR(Length(path[1] - path[0]), information_chain::jump_range, .01);
                const float size = static_cast<float>(field.GetCellSize());
                const auto cell_center = [size](florrbt::Vector2f point) {
                    return florrbt::Vector2f{(std::floor(point.x / size) + .5f) * size,
                                             (std::floor(point.y / size) + .5f) * size};
                };
                const auto impact = cell_center(path[1]);
                const auto midpoint = cell_center((path[0] + path[1]) * .5f);
                CHECK((field.Sample(origin->Plane(), impact) - .5f) * budget > 0.f);
                CHECK((field.Sample(origin->Plane(), midpoint) - .5f) * budget > 0.f);
                for (std::size_t j = 0; j < i; ++j)
                    CHECK(DistanceSq(path[1], fixture.information_paths[j][1]) > 1.f);
            }
        }
        CHECK(field.FieldRevision() > previous_revision);
    }

    // A living target still leaves terrain changes along the visible discharge.
    const auto target = fixture.field.InsertEntity(CreateMob(EMobType::Beetle, &fixture.field,
        origin->Pos() + florrbt::Vector2f{100.f, 0.f}, ERarity::Common));
    CHECK(target != nullptr);
    CHECK(target->SetDetachmentValue(.5f));
    fixture.information_paths.clear();
    EmitInformationBurst(*origin, 8.0, ERarity::Common);
    CHECK(target->Detachment().value > .5f);
    const float size = static_cast<float>(fixture.field.GetCellSize());
    const florrbt::Vector2f impact{(std::floor(target->Pos().x / size) + .5f) * size,
                                  (std::floor(target->Pos().y / size) + .5f) * size};
    CHECK(fixture.field.DetachmentField().Sample(origin->Plane(), impact) > .5f);
}

TEST(CharacterLifecycleRestartRestoresStableAreaPositionPlaneAndCollapse)
{
    SCharacterStore store;
    std::string identity, error;
    SWorldHandle previous;
    florrbt::Vector2f position;
    {
        CCharacterFixture fixture; auto& player = fixture.Login(); identity = player.CharacterId();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        const auto safe = fixture.field.NearestUnblockedPosition({1100.f, 1100.f}, game_config::mob_player_flower_radius);
        CHECK(safe); if (!safe) return;
        CHECK(fixture.garden.TransferPlayerEntityToWorld(player, fixture.field, *safe));
        player.GetEntity()->RestorePlaneState(EWorldPlane::Pallid, {.83f, EDetachmentPhase::Collapsing, 2.5f});
        player.m_cp_stack = {{48001, 1, 2}};
        position = player.GetEntity()->Pos(); previous = {fixture.field.GetId(), fixture.field.GetInstanceGeneration()};
        CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(player, error));
    }
    store.Reload();
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(!identity.empty() && player.CharacterId() == identity);
    CHECK(fixture.field.GetInstanceGeneration() != previous.generation);
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(player.GetWorld() == &fixture.field && player.GetEntity()); if (!player.GetEntity()) return;
    CHECK_NEAR(player.GetEntity()->Pos().x, position.x, .001f);
    CHECK_NEAR(player.GetEntity()->Pos().y, position.y, .001f);
    // Legacy Pallid saves retain detachment and collapse on the shared world layer.
    CHECK(player.GetEntity()->Plane() == EWorldPlane::Material);
    CHECK_NEAR(player.GetEntity()->Detachment().value, .83f, .0001f);
    CHECK(player.GetEntity()->Detachment().phase == EDetachmentPhase::Collapsing);
    CHECK_NEAR(player.GetEntity()->Detachment().lock_remaining, 2.5f, .0001f);
    CHECK(player.m_cp_stack.size() == 1 && player.m_cp_stack.back().count == 2);
}

TEST(CharacterLifecycleRestartRebindsPhantomBandageDebtToRestoredSlot)
{
    SCharacterStore store;
    std::string error;
    {
        CCharacterFixture fixture;
        auto& player = fixture.Login();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        CHECK(fixture.garden.TransferPlayerEntityToWorld(player, fixture.field, florrbt::Vector2f{1100.f, 1100.f}));
        auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
        const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
        CHECK(flower && bandage);
        if (!flower || !bandage) return;
        CAccountDataStore::SetSlot(player.GetInventoryAccountName(), 0,
            static_cast<std::uint8_t>(bandage->m_type), static_cast<std::uint8_t>(ERarity::Rare));
        flower->RestorePlaneState(EWorldPlane::Pallid, {.4f, EDetachmentPhase::Stable, 0.f});
        flower->LoadPetalSlot(0, bandage, ERarity::Rare);
        CHECK(flower->Detachment().HasDeferredLock());
        CHECK(flower->ApplyDetachmentDelta(.25f));
        CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(player, error));
    }

    store.Reload();
    CCharacterFixture fixture;
    auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
    CHECK(flower != nullptr);
    if (!flower) return;
    CHECK(flower->Detachment().HasDeferredLock());
    CHECK_NEAR(flower->Detachment().value, .4f, .0001f);
    CHECK_NEAR(flower->Detachment().deferred_delta, .25, .000001);
    CHECK(flower->Detachment().lock_slot == 0);
    CHECK(flower->Detachment().lock_slot_epoch == flower->GetSlots()[0].GetLifecycleEpoch());
    CHECK(flower->GetSlots()[0].m_p_proto &&
          flower->GetSlots()[0].m_p_proto->m_type == ToPetalType(EModPetalType::PhantomBandage));
}

TEST(CharacterLifecycleDeadMenuRestartConsumesCheckpointOnce)
{
    SCharacterStore store; std::string error;
    {
        CCharacterFixture fixture; auto& player = fixture.Login();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        CHECK(fixture.garden.TransferPlayerEntityToWorld(player, fixture.field, florrbt::Vector2f{1100.f, 1100.f}));
        player.m_cp_stack = {{48001, 1, 2}};
        auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity()); CHECK(flower); if (!flower) return;
        flower->EnterDeathState();
        CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(player, error));
        SCharacterLocation saved; CHECK(CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), saved));
        CHECK(!saved.alive && saved.checkpoints.size() == 1 && saved.checkpoints.back().count == 2);
    }
    store.Reload();
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(player.GetWorld() == &fixture.field && player.GetEntity() && !player.GetEntity()->IsDead());
    CHECK(player.m_cp_stack.size() == 1 && player.m_cp_stack.back().count == 1);
    CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(player, error));
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(player.m_cp_stack.size() == 1 && player.m_cp_stack.back().count == 1);
}

TEST(CharacterLifecycleTransientAndNpcBodiesKeepRealLocation)
{
    SCharacterStore store; std::string error;
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(CCharacterService::SaveLocation(player));
    SCharacterLocation before; CHECK(CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), before));
    CHECK(fixture.garden.TransferPlayerEntityToWorld(player, fixture.transient, florrbt::Vector2f{1100.f, 1100.f}));
    CHECK(!CCharacterService::SaveLocation(player));
    SCharacterLocation after; CHECK(CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), after));
    CHECK(after.map_key == before.map_key && after.x == before.x && after.y == before.y);
    CHECK(fixture.transient.TransferPlayerEntityToWorld(player, fixture.garden, florrbt::Vector2f{1100.f, 1100.f}));
    auto mob = CreateMob(EMobType::Bee, &fixture.garden, {1200.f, 1200.f}, ERarity::Common);
    auto* npc = fixture.garden.InsertEntity(std::move(mob)); CHECK(npc); if (!npc) return;
    CHECK(CWorldTransfer::Possess(player, fixture.garden, npc->GetHandle()));
    CHECK(player.HasNpcInventory());
    CHECK(!CCharacterService::SaveLocation(player));
    CHECK(CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), after));
    CHECK(after.map_key == fixture.garden.GetMapName());
    CHECK_NEAR(after.x, 1100.f, .001f);
}

TEST(CharacterLifecycleGardenSelectionPersistsFreshLocationOnly)
{
    SCharacterStore store; std::string error;
    {
        CCharacterFixture fixture; auto& player = fixture.Login();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        CHECK(fixture.garden.TransferPlayerEntityToWorld(player, fixture.field, florrbt::Vector2f{1100.f, 1100.f}));
        player.GetEntity()->RestorePlaneState(EWorldPlane::Pallid, {.82f, EDetachmentPhase::Collapsing, 2.f});
        player.m_cp_stack = {{48001, 1, 2}};
        CAccountDataStore::AddItem(player.GetAccountName(), static_cast<std::uint8_t>(EPetalType::Basic),
                                  static_cast<std::uint8_t>(ERarity::Common), 7);
        const auto inventory = CAccountDataStore::GetInventory(player.GetAccountName());
        const auto identity = player.CharacterId();
        CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(player, error));
        CHECK(CPlayerLifecycleService{}.SelectGardenFromMenu(player, fixture, error));
        SCharacterLocation saved; CHECK(CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), saved));
        CHECK(saved.map_key == "garden" && !saved.has_position && saved.checkpoints.empty());
        CHECK_NEAR(saved.detachment, .82f, .0001f);
        CHECK(saved.detachment_phase == static_cast<std::uint8_t>(EDetachmentPhase::Collapsing));
        CHECK(player.CharacterId() == identity && CAccountDataStore::GetInventory(player.GetAccountName()) == inventory);
    }
    store.Reload();
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(player.GetWorld() == &fixture.garden && player.m_cp_stack.empty());
}

TEST(CharacterLifecycleResumeValidatesPlaneMapAndControllerPermission)
{
    SCharacterStore store; std::string error;
    SCharacterLocation saved;
    saved.map_key = "test"; saved.x = -10000; saved.y = 1.e8; saved.has_position = true;
    saved.plane = ECharacterPlane::Pallid;
    saved.detachment = .92; saved.detachment_phase = 1; saved.detachment_lock_remaining = 1.5;
    CHECK(CAccountDataStore::SaveCharacterLocation("character-fixture", saved, &error));
    {
        CCharacterFixture fixture; fixture.field.SetPallidEnabled(false);
        auto& player = fixture.Login();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        CHECK(player.GetWorld() == &fixture.field && player.GetEntity()); if (!player.GetEntity()) return;
        CHECK(player.GetEntity()->Plane() == EWorldPlane::Material);
        CHECK_NEAR(player.GetEntity()->Detachment().value, .92, .0001);
        CHECK(player.GetEntity()->Detachment().phase == EDetachmentPhase::Collapsing);
        CHECK_NEAR(player.GetEntity()->Detachment().lock_remaining, 1.5, .0001);
        CHECK(!fixture.field.CircleBlockedByWall(player.GetEntity()->Pos(), player.GetEntity()->WallCollisionRadius()));
    }
    struct CDenyResume final : COpenController
    {
        bool ValidatePlayerTransition(const SPlayerTransitionView&, EPlayerTransitionSide, std::string&) const override
        { return false; }
    };
    CHECK(CAccountDataStore::SaveCharacterLocation("character-fixture", saved, &error));
    {
        CCharacterFixture fixture; fixture.field.SetController(std::make_unique<CDenyResume>());
        auto& player = fixture.Login();
        CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
        CHECK(player.GetWorld() == &fixture.garden);
    }
    saved.map_key = "removed-map";
    CHECK(CAccountDataStore::SaveCharacterLocation("character-fixture", saved, &error));
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    CHECK(player.GetWorld() == &fixture.garden && player.m_cp_stack.empty());
}

TEST(CharacterRewardDropWaitsForCommitSurvivesRetryAndReplayWithoutHealing)
{
    SCharacterStore store; std::string error;
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity()); CHECK(flower); if (!flower) return;
    flower->Health() = 7.f;
    auto count_basic = [&]() {
        std::uint32_t count = 0;
        for (const auto& item : CAccountDataStore::GetInventory(player.GetAccountName()))
            if (item.petal_type == static_cast<std::uint8_t>(EPetalType::Basic) &&
                item.rarity == static_cast<std::uint8_t>(ERarity::Common)) count += item.count;
        return count;
    };
    const auto before = count_basic();
    CHECK(CAccountDataStore::Flush(&error));
    auto blocked = store.path; blocked += ".tmp";
    CHECK(std::filesystem::create_directory(blocked));
    auto* drop = dynamic_cast<CDrop*>(fixture.garden.InsertEntity(std::make_unique<CDrop>(
        &fixture.garden, flower->Pos(), EPetalType::Basic, ERarity::Common, drop_owner_all, 1.f, 2)));
    CHECK(drop); if (!drop) { std::filesystem::remove(blocked); return; }
    drop->RestoreRuntime(0.f, 0.f, 1.f);
    CHECK(!drop->PickUpTo(player));
    CHECK(drop->HasPendingReward() && !drop->IsMarkedForDes());
    const auto sequence = drop->PendingRewardSequence();
    const auto experience = drop->PendingRewardExperience();
    CHECK(sequence != 0 && count_basic() == before + 2);
    CHECK(!drop->PickUpTo(player));
    drop->OnTickActions(100000.f);
    CHECK(!drop->IsMarkedForDes() && drop->GetStackNum() == 2 && drop->PendingRewardSequence() == sequence);
    CHECK(count_basic() == before + 2);
    CHECK_NEAR(flower->Health(), 7.f, .0001f);
    auto* neighbor = dynamic_cast<CDrop*>(fixture.garden.InsertEntity(std::make_unique<CDrop>(
        &fixture.garden, flower->Pos(), EPetalType::Basic, ERarity::Common, drop_owner_all, 30.f, 3)));
    CHECK(neighbor); if (neighbor)
    {
        neighbor->RestoreRuntime(0.f, 0.f, 30.f); neighbor->OnTickActions(0.f);
        CHECK(neighbor->GetStackNum() == 3 && drop->GetStackNum() == 2);
    }
    CHECK(std::filesystem::remove(blocked));
    CHECK(CAccountDataStore::Flush(&error));
    drop->OnTickActions(0.f);
    CHECK(drop->IsMarkedForDes() && drop->RemovalReason() == EEntityRemovalReason::Consumed);
    CHECK(count_basic() == before + 2);
    auto* replay = dynamic_cast<CDrop*>(fixture.garden.InsertEntity(std::make_unique<CDrop>(
        &fixture.garden, flower->Pos(), EPetalType::Basic, ERarity::Common, drop_owner_all, 1.f, 2)));
    CHECK(replay); if (!replay) return;
    CHECK(replay->RestorePendingReward(player.GetAccountName(), sequence, experience));
    replay->OnTickActions(100000.f);
    CHECK(replay->IsMarkedForDes() && replay->RemovalReason() == EEntityRemovalReason::Consumed);
    CHECK(count_basic() == before + 2);
}

TEST(CharacterRewardIsolatedDropRetainsTemporaryInventoryBehavior)
{
    SCharacterStore store; std::string error;
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    const auto real_inventory = CAccountDataStore::GetInventory(player.GetAccountName());
    fixture.garden.SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(player.HasIsolatedProgress());
    auto* drop = dynamic_cast<CDrop*>(fixture.garden.InsertEntity(std::make_unique<CDrop>(
        &fixture.garden, player.GetEntity()->Pos(), EPetalType::Basic, ERarity::Common, drop_owner_all, 30.f, 2)));
    CHECK(drop); if (!drop) return;
    drop->RestoreRuntime(0.f, 0.f, 30.f);
    CHECK(drop->PickUpTo(player));
    CHECK(!drop->HasPendingReward() && drop->IsMarkedForDes());
    CHECK(CAccountDataStore::GetInventory(player.GetAccountName()) == real_inventory);
}

TEST(CharacterLifecycleAreaFactPublishesOnlyCommittedArrivals)
{
    SCharacterStore store; std::string error;
    CCharacterFixture fixture; auto& player = fixture.Login();
    CHECK(CPlayerLifecycleService{}.StartFromMenu(player, fixture, error));
    auto events = fixture.garden.GameplayEvents().ReadAfter(0);
    CHECK(events.events.size() == 1);
    if (!events.events.empty())
    {
        const auto* arrival = std::get_if<SAreaEntered>(&events.events.back()->payload);
        CHECK(arrival && arrival->actor.character_id == player.CharacterId() &&
              arrival->actor.entity.RefersTo(player.GetEntity()->GetHandle()));
    }
    const auto latest = events.latest_sequence;
    CHECK(CPlayerLifecycleService{}.SpawnPlayer(player, fixture.garden, EPlayerSpawnReason::Respawn));
    CHECK(fixture.garden.GameplayEvents().ReadAfter(latest).events.empty());
    fixture.field.EnterRecovery("fixture blocks arrival");
    CHECK(!CPlayerLifecycleService{}.SpawnPlayer(player, fixture.field, EPlayerSpawnReason::Login));
    CHECK(fixture.field.GameplayEvents().ReadAfter(0).events.empty());
}
