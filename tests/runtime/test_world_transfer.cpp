#include "support/transition_controllers.h"

using namespace runtime_test;

namespace
{
class SRejectArrivalController : public IGameController
{
  public:
    void OnTick(CGameWorld&, float) override {}
    std::string_view SnapshotKey() const override { return "test.reject_arrival"; }
    bool ValidatePlayerTransition(const SPlayerTransitionView&, EPlayerTransitionSide side, std::string& error) const override
    {
        if (side != EPlayerTransitionSide::Arrival) return true;
        error = "Destination refused during preflight"; return false;
    }
};
}

TEST(TransferPreflightFailureHasNoDepartureEffectsOrReservedIds)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 104), target("data/maps/test.tmj", 105);
    int leave_calls = 0;
    source.SetController(std::make_unique<SDestructiveLeaveController>(&leave_calls));
    target.SetController(std::make_unique<SRejectArrivalController>());
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "leave-hook");
    player.Authenticate("leave-hook");
    auto* original = Spawn(source, EMobType::Bee); player.SetOwnedEntity(original);
    const auto result = source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f});
    CHECK(!result && !result.error.empty());
    CHECK(player.GetEntity() == original && !original->IsMarkedForDes() && target.GetEntityCount() == 0);
    CHECK(leave_calls == 0);
    CHECK(Spawn(target, EMobType::Bee)->Id() == 0);
}

TEST(IntrinsicArmorRoundTripPreservesSignedDamageSemantics)
{
    Session();
    SMobStats stats; stats.max_health = 10.f; stats.armor = -3.f;
    CJsonOwner data = CaptureMobBaseStats(stats);
    const SMobStats restored = ReadMobBaseStats(CSnapshotReader(data.get()), SMobStats{});
    CHECK_NEAR(restored.armor, -3.f, 0.0001);
    CGameWorld world("data/maps/test.tmj", 106);
    world.SetController(nullptr);
    CMob<SMobStats> mob(&world, {500.f, 500.f}, 10.f, EMobType::Bee, ERarity::Common, restored);
    mob.TakeDamage(1.f, nullptr, EDamageType::Normal);
    CHECK_NEAR(mob.Health(), 6.f, 0.0001);
}

TEST(WorldDeletionDoesNotRepeatLeaveHooksOrUseTheirDeletedEntity)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    std::uint32_t player_id = 1;
    for (bool remove_now : {false, true})
    {
        auto* world = module->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
        CHECK(world != nullptr); if (!world) return;
        int leave_calls = 0;
        world->SetController(std::make_unique<SDestructiveLeaveController>(&leave_calls, remove_now));
        CPlayer* player = fixture.Player(*world, player_id++);
        const auto world_id = world->GetId();
        CHECK(module->DestroyWorldById(world_id));
        CHECK(leave_calls == 1);
        fixture.World().FlushEntityRemovals();
        CHECK(!player->GetEntity() && (player->NeedsRespawn() || player->HasOwnedEntity()));
    }
}

TEST(LeavingPvpRestoresThePlayerFlowerCooperativeTeam)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 107), target("data/maps/test.tmj", 108);
    source.SetController(CreateWorldController(world_controller_keys::pvp));
    target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "pvp-transfer");
    player.Authenticate("pvp-transfer");
    auto* flower = Spawn(source, EMobType::PlayerFlower);
    player.SetOwnedEntity(flower);
    source.GetController()->OnPlayerArrivalCommitted(source, player);
    CHECK(flower->Team() != game_config::mob_player_flower_team);
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(player.GetEntity() == flower);
    CHECK(flower->Team() == game_config::mob_player_flower_team);
}

TEST(DandelionTransferPreservesRemainingAmmoAndDoesNotRefillSpentAmmo)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 109), target("data/maps/test.tmj", 110);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "dandelion-transfer"); player.Authenticate("dandelion-transfer");
    auto* dandelion = Spawn(source, EMobType::Dandelion); player.SetOwnedEntity(dandelion);
    dandelion->Tick(0.f);
    std::vector<CDandelionMissile*> missiles;
    source.ForEachEntity([&](CEntity* entity) {
        if (auto* missile = dynamic_cast<CDandelionMissile*>(entity); missile && missile->GetOwner() == dandelion)
            missiles.push_back(missile);
    });
    CHECK(missiles.size() > 1); if (missiles.size() <= 1) return;
    auto* fired = missiles.front();
    CHECK(fired->Fire({1.f, 0.f}, 100.f, 1.f));
    const auto owner_ref = dandelion->GetHandle();
    const float health = missiles.back()->Health();
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(player.GetEntity() == dandelion && source.ResolveEntity(owner_ref) == nullptr);
    CHECK(fired->IsMarkedForDes()); // fired projectiles retain their old cleanup policy
    for (size_t i = 1; i < missiles.size(); ++i)
        CHECK(missiles[i]->GameWorld() == &target && missiles[i]->GetOwner() == dandelion && missiles[i]->IsAttachedToOwner());
    CHECK_NEAR(missiles.back()->Health(), health, 0.0001);
    source.FlushEntityRemovals(); CHECK(source.GetEntityCount() == 0);
    CHECK(target.GetEntityCount() == missiles.size());
    dandelion->Tick(0.f); CHECK(target.GetEntityCount() == missiles.size());
    CHECK(dynamic_cast<IAttackableMob*>(dandelion)->TryAttack(nullptr));
    for (size_t i = 0; i <= missiles.size(); ++i) dandelion->Tick(1.f);
    CHECK(target.TransferPlayerEntityToWorld(player, source, florrbt::Vector2f{800.f, 800.f}));
    target.FlushEntityRemovals(); CHECK(target.GetEntityCount() == 0);
    dandelion->Tick(0.f); CHECK(source.GetEntityCount() == 1);
}
TEST(DandelionTransferredBeforeAmmoSpawnInitializesOnlyInDestination)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 111), target("data/maps/test.tmj", 112);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "dandelion-unloaded-transfer");
    player.Authenticate("dandelion-unloaded-transfer");
    auto* dandelion = Spawn(source, EMobType::Dandelion);
    player.SetOwnedEntity(dandelion);

    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    dandelion->Tick(0.f);
    CHECK(source.GetEntityCount() == 0 && target.GetEntityCount() > 1);
    target.ForEachEntity([&](CEntity* entity) {
        if (auto* missile = dynamic_cast<CDandelionMissile*>(entity))
            CHECK(missile->GetOwner() == dandelion && missile->IsAttachedToOwner());
    });

}
