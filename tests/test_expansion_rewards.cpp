#include "test_framework.h"
#include "Server/Game/gamecontrollers/open_reward_service.h"
#include "Server/Game/gamecontext.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/player.h"
#include "Server/Game/entities/flower.h"
#include "Server/Game/entities/drop.h"
#include "Server/Game/entities/petals/petal.h"
#include "Shared/drop_rate.h"
#include <iterator>
#include <limits>

bool RegisterPetals(std::string& error);

namespace
{
using P = EPetalType;
using R = ERarity;
const P orb = ToPetalType(EModPetalType::Orb);

SInventoryItem Item(P petal, R rarity, uint32_t count = 1)
{
    return { static_cast<uint8_t>(petal), static_cast<uint8_t>(rarity), count };
}

struct RewardFixture
{
    static const char* Map()
    {
        std::string error;
        CHECK(RegisterPetals(error));
        CHECK(RegisterMobs(error));
        return "data/maps/test.tmj";
    }
    CGameWorld world{ Map(), 973 };
    CPlayer player{ sf::TcpSocket{}, 8101, "expansion-rewards" };
    CFlower* flower = nullptr;
    const std::string account = "@sandbox:expansion-rewards:" + std::to_string(player.SessionGeneration());

    RewardFixture()
    {
        world.SetController(nullptr);
        world.ClearEntitiesForRestore();
        CHECK(CAccountDataStore::RestoreSandboxAccount(account, SPlayerAccount{}));
        player.Authenticate(account);
        auto entity = std::make_unique<CNormalFlower>(&world, florrbt::Vector2f{ 2000, 2000 }, 20,
                                                     EMobType::NormalFlower, R::Common, SFlowerStats{});
        flower = static_cast<CFlower*>(world.InsertEntity(std::move(entity)));
        CHECK(flower != nullptr);
        player.BindRestoredEntity(flower);
        CHECK(player.GetEntity() == flower);
    }
    ~RewardFixture()
    {
        player.BindRestoredEntity(nullptr);
        world.SetGameContext(nullptr);
        CAccountDataStore::RemoveSandboxAccount(account);
    }
    void Own(const SPlayerAccount& state)
    {
        CHECK(CAccountDataStore::RestoreSandboxAccount(player.GetInventoryAccountName(), state));
    }
    CPetalSlot& Equip(P petal, R rarity, int index = 0)
    {
        flower->LoadPetalSlot(index, FindPetalPrototype(petal), rarity);
        auto& slot = flower->GetSlots()[index];
        CHECK(slot.m_p_proto && slot.m_p_proto->m_type == petal);
        return slot;
    }
};

std::vector<SDropRate> BaseDrops(R rarity = R::Ultra)
{
    return { { P::Peas, rarity, .191 }, { P::Grapes, rarity, .191 },
             { P::Cotton, rarity, .662 }, { P::MysteriousStick, rarity, .026 } };
}

void CheckBase(const std::vector<SDropRate>& drops, R rarity = R::Ultra)
{
    const P expected[] = { P::Peas, P::Grapes, P::Cotton, P::MysteriousStick };
    CHECK(drops.size() == std::size(expected));
    for (size_t i = 0; i < std::min(drops.size(), std::size(expected)); ++i)
        CHECK(drops[i].type == expected[i] && drops[i].rarity == rarity);
}

std::vector<SDropRate> CrownDrops()
{
    return { { P::PharaohCrown, R::Unique, .004 }, { P::Ankh, R::Ultra, .984 } };
}

// Only external capabilities are faked; tests call real reward and pickup functions.
struct RewardServices : IPlayerDirectory, IPlayerUpdates, IWorldEffects, ISceneTransitions,
                        IGameEventSink, IGameWorldResolver, IUniquePetalAccess,
                        IChatDelivery, IPartyDelivery
{
    std::vector<std::unique_ptr<CPlayer>> players;
    bool accept_claim = false;
    int claim_calls = 0;
    const std::vector<std::unique_ptr<CPlayer>>& GetPlayers() const override { return players; }
    CPlayer* FindPlayerById(uint32_t) const override { return nullptr; }
    bool QueueOwnerStateUpdate(CPlayer&) override { return true; }
    bool QueueInventoryUpdate(CPlayer&) override { return true; }
    void SendCodexDelta(CPlayer&, uint8_t, uint8_t, uint32_t) override {}
    bool QueueSkillResult(CPlayer&, ESkillRequestResult, uint8_t, uint8_t) override { return true; }
    bool DeliverChat(CPlayer&, const SChatEntry&) override { return true; }
    bool DeliverParty(CPlayer&, const SPartyState&) override { return true; }
    void BroadcastLightningChain(CGameWorld&, const std::vector<florrbt::Vector2f>&, uint8_t) override {}
    void BroadcastTerrainDelta(CGameWorld&, uint8_t, uint16_t, uint16_t, uint32_t) override {}
    void BroadcastTerrainWallRemove(CGameWorld&, florrbt::Vector2f, florrbt::Vector2f) override {}
    void NotifyPlayerWorldChanged(CPlayer&) override {}
    void NotifyPlayerStateChanged(CPlayer&) override {}
    void NotifyPlayerRulesChanged(CPlayer&) override {}
    bool ShouldReportRarity(R, int) const override { return false; }
    bool ReportMob(std::string_view, R, std::string_view) override { return true; }
    bool ReportMobSpawn(CGameWorld&, std::string_view, R, std::string_view) override { return true; }
    bool ReportPetal(std::string_view, R, std::string_view, std::string_view) override { return true; }
    CGameWorld* FindWorldById(uint32_t) const override { return nullptr; }
    CGameWorld* GetMainWorld() const override { return nullptr; }
    std::vector<CGameWorld*> GetWorlds() const override { return {}; }
    std::vector<CGameWorld*> FindWorldsByMapName(const std::string&) const override { return {}; }
    CGameWorld* CreateRoomGameWorld(int) override { return nullptr; }
    uint64_t GetTick() const override { return 0; }
    bool IsUniquePetalOwned(P) const override { return false; }
    bool ClaimUniquePetal(CPlayer&, P petal) override
    {
        CHECK(petal == P::PharaohCrown);
        ++claim_calls;
        return accept_claim;
    }
};
} // namespace

TEST(ExpansionRewardsRequireAnEquippedPrimaryOrbOfSufficientQuality)
{
    RewardFixture f;
    auto drops = BaseDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CheckBase(drops);
    SPlayerAccount owned;
    owned.inventory = { Item(orb, R::Super) };
    owned.secondary_slots = { Item(orb, R::Ultra) };
    f.Own(owned);
    drops = BaseDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CheckBase(drops); // inventory and secondary slots do not satisfy primary equipment
    for (R rarity : { R::Common, R::Unusual, R::Rare, R::Epic, R::Legendary, R::Mythic })
    {
        f.Equip(orb, rarity);
        drops = BaseDrops();
        COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
        CheckBase(drops);
    }
}

TEST(ExpansionRewardsReplaceEachBaseRollOnceAndCapAtTheRecipientsOrb)
{
    RewardFixture f;
    f.Equip(orb, R::Ultra);
    auto drops = BaseDrops(R::Super);
    const P expected[] = { P::Blueberries, P::Blueberries, P::MagicCotton, P::MagicStick };
    const auto originals = drops;
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == originals.size());
    for (size_t i = 0; i < std::min(drops.size(), std::size(expected)); ++i)
    {
        CHECK(drops[i].type == expected[i] && drops[i].rarity == R::Ultra);
        CHECK_NEAR(drops[i].drop_rate, originals[i].drop_rate, 1e-12);
    }
    f.Equip(orb, R::Super, 1);
    drops = BaseDrops(R::Mythic);
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    for (const auto& drop : drops) CHECK(drop.rarity == R::Mythic); // no upward promotion
    drops = BaseDrops(R::Eternal);
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    for (const auto& drop : drops) CHECK(drop.rarity == R::Super); // highest active primary Orb
    f.player.BindRestoredEntity(nullptr);
    drops = BaseDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CheckBase(drops); // a different/no controlled body cannot borrow this flower's Orb
}

TEST(ExpansionRewardsIgnoreUnavailableOrBannedOrbs)
{
    RewardFixture f;
    auto& slot = f.Equip(orb, R::Super);
    slot.m_available = false;
    auto drops = BaseDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CheckBase(drops);
    slot.m_available = true;
    slot.SetPolicyBan(true);
    drops = BaseDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CheckBase(drops);
}

TEST(ExpansionRewardsPreserveLegacyLowOrbConversionRules)
{
    RewardFixture f;
    f.Equip(orb, R::Common);
    const P bases[] = { P::Rose, P::Leaf, P::GoldenLeaf, P::Bubble, P::ThirdEye, P::Missile, P::Lightning, P::Cactus };
    const P variants[] = { orb, ToPetalType(EModPetalType::MagicLeaf), ToPetalType(EModPetalType::MagicLeaf),
        ToPetalType(EModPetalType::MagicBubble), ToPetalType(EModPetalType::MagicEye),
        ToPetalType(EModPetalType::MagicMissile), ToPetalType(EModPetalType::MagicLightning),
        ToPetalType(EModPetalType::MagicCactus) };
    std::vector<SDropRate> drops;
    for (P base : bases) drops.push_back({ base, R::Super, .5 });
    drops.push_back({ P::Cotton, R::Super, .5 });
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == std::size(bases) + 1);
    for (size_t i = 0; i < std::size(bases); ++i)
        CHECK(drops[i].type == variants[i] && drops[i].rarity == R::Common);
    CHECK(drops.back().type == P::Cotton && drops.back().rarity == R::Super);
}

TEST(ExpansionRewardsPharaohCrownCountsOwnedCopiesAcrossAllInventoryContainers)
{
    RewardFixture f;
    SPlayerAccount owned;
    owned.inventory = { Item(P::Basic, R::Super, 3), Item(P::Rock, R::Unique),
                        Item(P::None, R::Super, std::numeric_limits<uint32_t>::max()) };
    f.Own(owned);
    for (int i = 0; i < 4; ++i) f.Equip(P::Basic, R::Super, i);
    auto drops = CrownDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 1 && drops.front().type == P::Ankh); // runtime-only equipment is not ownership
    owned.inventory = { Item(P::Basic, R::Super) };
    owned.slots = { Item(P::Rock, R::Super) };
    owned.secondary_slots = { Item(P::Leaf, R::Super), Item(P::Leaf, R::Super) };
    f.Own(owned);
    for (auto& slot : f.flower->GetSlots()) slot.ClearPetal();
    drops = CrownDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 2 && drops.front().type == P::PharaohCrown);
    CHECK(drops.front().rarity == R::Unique);
    owned = {};
    owned.inventory = { Item(P::Basic, R::Super, 4) };
    f.Own(owned);
    drops = CrownDrops();
    drops.push_back({ P::PharaohCrown, R::Unique, .004 });
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 2); // four copies qualify; repeat Super rolls emit at most one crown
    CHECK(CAccountDataStore::GetInventory(f.account) == owned.inventory); // no early grant/claim
}

TEST(ExpansionRewardsPharaohCrownUsesTheActiveInventoryScope)
{
    RewardFixture f;
    SPlayerAccount global;
    global.inventory = { Item(P::Basic, R::Super, 4) };
    f.Own(global);
    const SWorldHandle scope{ f.world.GetId(), f.world.GetInstanceGeneration() };
    CHECK(f.player.RestoreIsolatedProgress(scope, SPlayerAccount{}));
    auto drops = CrownDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 1 && drops.front().type == P::Ankh);
    f.Own(global);
    drops = CrownDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 2 && drops.front().type == P::PharaohCrown);
}

TEST(ExpansionRewardsCrownPickupStillRequiresTheExistingUniqueClaimService)
{
    RewardServices services;
    CExtensionRuntime extensions;
    std::string error;
    CHECK(extensions.Init(services, services, services, error));
    CGameContext context(services, services, services, services, services, services, services, extensions);
    RewardFixture f;
    f.world.SetGameContext(&context);
    SPlayerAccount owned;
    owned.inventory = { Item(P::Basic, R::Super, 4) };
    f.Own(owned);
    auto drops = CrownDrops();
    COpenRewardService::PersonalizeDropsForPlayer(drops, f.player);
    CHECK(drops.size() == 2 && services.claim_calls == 0);
    CDrop drop(&f.world, f.flower->Pos(), P::PharaohCrown, R::Unique, drop_owner_all, 30);
    drop.RestoreRuntime(0, 0, 30);
    CHECK(!drop.PickUpTo(f.player));
    CHECK(services.claim_calls == 1 && !drop.IsMarkedForDes());
    services.accept_claim = true;
    CHECK(drop.PickUpTo(f.player));
    CHECK(services.claim_calls == 2 && drop.IsMarkedForDes());
    CHECK(!drop.PickUpTo(f.player));
    CHECK(services.claim_calls == 2);
    CHECK(CAccountDataStore::GetInventory(f.account) == owned.inventory);
}
