#include "open_reward_service.h"
#include "../../../Shared/drop_stack.h"
#include "../../../Engine/logger.h"
#include "../../../Shared/drop_rate.h"
#include "../../../Shared/config/mob_config.h"
#include "../../../Shared/config/petal_config.h"
#include "../../../Shared/config/server_config.h"
#include "../../../Shared/config/world_config.h"
#include "../controllers/melee_controller.h"
#include "../entities/drop.h"
#include "../entities/flower.h"
#include "../entities/mob.h"
#include "../entities/petals/petal.h"
#include "../gamecontext.h"
#include "../gameworld.h"
#include "../player.h"
#include "../extensions/extension_services.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
std::vector<CPlayer*> SquadMembers(CGameWorld& world, CPlayer& player)
{
    const auto* squads = world.Extensions().Find<ISquadView>();
    return squads ? squads->Members(player) : std::vector<CPlayer*>{&player};
}
std::uint32_t SquadRoot(CGameWorld& world, CPlayer& player)
{
    const auto* squads = world.Extensions().Find<ISquadView>();
    return squads ? squads->RootId(player) : player.GetId();
}
struct lootable_player
{
    CPlayer* player = nullptr;
    float damage = 0.f;
};

bool MatchesRewardScope(CGameWorld& world, const CPlayer& player)
{
    CGameWorld* scope = world.GameContext() ? world.GameContext()->Worlds().AffiliationWorld(world) : &world;
    if (!scope) return false;
    const bool isolated = scope->GetController() && scope->GetController()->UsesIsolatedProgress();
    return isolated ? player.HasIsolatedProgress() &&
        player.ProgressWorld() == SWorldHandle{scope->GetId(), scope->GetInstanceGeneration()} :
        !player.HasIsolatedProgress();
}

bool IsActivePlayer(const CGameContext* context, const CPlayer* player)
{
    if (!context || !player) return false;
    for (const auto& existing : context->Players())
        if (existing.get() == player) return true;
    return false;
}

bool DefeatRewardsSuppressed(CGameWorld& world, const CMobBase& mob)
{
    if (mob.HasTag(EEntityTag::NoDefeatRewards)) return true;

    const auto* controller = dynamic_cast<const CSummonedMeleeController*>(mob.GetController());
    if (!controller) return false;

    CGameContext* context = world.GameContext();
    CEntity* owner = controller->GetOwner(&world);
    return context && owner && context->FindPlayerFromEntity(owner) != nullptr;
}

std::string GetMobName(const CMobBase& mob)
{
    const CMobPrototype* proto = FindMobPrototype(mob.GetMobType());
    return proto && !proto->m_name.empty() ? proto->m_name : std::string(GetMobTypeName(mob.GetMobType()));
}

float TotalDamageRecorded(const CMobBase& mob)
{
    float total = 0.f;
    for (const CDamageData& damage_data : mob.GetDamageData())
        if (damage_data.m_total_dmg > 0.f) total += damage_data.m_total_dmg;
    return total;
}

std::string DamageSummary(const CMobBase& mob)
{
    const CGameContext* context = const_cast<CMobBase&>(mob).GameContext();
    std::vector<const CDamageData*> records;
    records.reserve(mob.GetDamageData().size());
    for (const CDamageData& damage_data : mob.GetDamageData())
        if (damage_data.m_total_dmg > 0.f) records.push_back(&damage_data);

    std::sort(records.begin(), records.end(),
              [](const CDamageData* lhs, const CDamageData* rhs) { return lhs->m_total_dmg > rhs->m_total_dmg; });

    std::ostringstream output;
    for (size_t i = 0; i < records.size() && i < 5; ++i)
    {
        if (i > 0) output << ", ";
        const CDamageData& record = *records[i];
        const CPlayer* player = record.ResolvePlayer(context);
        output << (player ? player->GetName() : "<offline>") << "#"
               << (player ? player->GetId() : 0) << "=" << record.m_total_dmg;
    }
    if (records.size() > 5) output << ", ...";
    std::string result = output.str();
    return result.empty() ? "<none>" : result;
}

std::string LootableSummary(const std::vector<lootable_player>& players)
{
    std::ostringstream output;
    for (size_t i = 0; i < players.size(); ++i)
    {
        if (i > 0) output << ", ";
        const lootable_player& entry = players[i];
        output << (entry.player ? entry.player->GetName() : "<null>") << "#"
               << (entry.player ? entry.player->GetId() : 0) << "=" << entry.damage;
    }
    std::string result = output.str();
    return result.empty() ? "<none>" : result;
}

std::string DropSummary(const std::vector<SDropRate>& drops)
{
    std::ostringstream output;
    for (size_t i = 0; i < drops.size(); ++i)
    {
        if (i > 0) output << ", ";
        output << GetRarityName(drops[i].rarity) << " " << GetPetalTypeName(drops[i].type);
    }
    std::string result = output.str();
    return result.empty() ? "<none>" : result;
}

EPetalType MagicVariantForDrop(EPetalType type)
{
    switch (type)
    {
    case EPetalType::Rose:
        return ToPetalType(EModPetalType::Orb);
    case EPetalType::Leaf:
    case EPetalType::GoldenLeaf:
        return ToPetalType(EModPetalType::MagicLeaf);
    case EPetalType::Bubble:
        return ToPetalType(EModPetalType::MagicBubble);
    case EPetalType::ThirdEye:
        return ToPetalType(EModPetalType::MagicEye);
    case EPetalType::Missile:
        return ToPetalType(EModPetalType::MagicMissile);
    case EPetalType::Lightning:
        return ToPetalType(EModPetalType::MagicLightning);
    case EPetalType::Cactus:
        return ToPetalType(EModPetalType::MagicCactus);
    default:
        return EPetalType::None;
    }
}

ERarity HighestEquippedOrbRarity(const CPlayer& player)
{
    const auto* flower = dynamic_cast<const CFlower*>(player.GetEntity());
    if (!flower) return ERarity::Null;

    ERarity highest = ERarity::Null;
    for (const CPetalSlot& slot : flower->GetSlots())
    {
        if (!slot.m_available || slot.IsBanned() || !slot.m_p_proto) continue;
        if (slot.m_p_proto->m_type != ToPetalType(EModPetalType::Orb)) continue;
        if (GetRaritySortRank(slot.m_stored_rarity) > GetRaritySortRank(highest))
            highest = slot.m_stored_rarity;
    }
    return highest;
}

void ConvertDropsToMagicVariants(std::vector<SDropRate>& drops, const CPlayer& player)
{
    const ERarity orb_rarity = HighestEquippedOrbRarity(player);
    if (orb_rarity == ERarity::Null) return;

    const float rarity_cap = GetRaritySortRank(orb_rarity);
    for (SDropRate& drop : drops)
    {
        const EPetalType expansion_type = expansion_drop_rates::MagicVariantForBasePetal(drop.type);
        if (expansion_type != EPetalType::None)
        {
            // New Wiki variants require an active primary Ultra+ Orb. Keep this
            // gate local: legacy magic conversions intentionally accept lower Orbs.
            if (!IsAtLeastRarity(orb_rarity, ERarity::Ultra)) continue;
            drop.type = expansion_type;
            if (GetRaritySortRank(drop.rarity) > rarity_cap) drop.rarity = orb_rarity;
            continue;
        }
        const EPetalType magic_type = MagicVariantForDrop(drop.type);
        if (magic_type == EPetalType::None) continue;
        drop.type = magic_type;
        if (GetRaritySortRank(drop.rarity) > rarity_cap) drop.rarity = orb_rarity;
    }
}

bool OwnsPharaohCrownPrerequisites(const CPlayer& player)
{
    if (!player.IsAuthenticated()) return false;
    // The cached body says OWN at least four Super petals, not equip four.
    // Equipped cards are removed from the backpack, so count all three persisted
    // containers in the same scope that will receive the reward. Never count
    // temporary runtime slots or borrow inventory from the player's login scope.
    std::uint32_t remaining = 4;
    const auto count_owned = [&remaining](const std::vector<SInventoryItem>& items) {
        for (const auto& item : items)
        {
            if (!IsKnownPetalTypeId(item.petal_type) || item.rarity != static_cast<uint8_t>(ERarity::Super))
                continue;
            remaining -= std::min(remaining, item.count);
            if (remaining == 0) return true;
        }
        return false;
    };
    const auto& account = player.GetInventoryAccountName();
    return count_owned(CAccountDataStore::GetInventory(account)) ||
           count_owned(CAccountDataStore::GetSlots(account)) ||
           count_owned(CAccountDataStore::GetSecondarySlots(account));
}

void LogSuperLootIssue(const CMobBase& mob, const std::string& reason)
{
    const SMobStats* stats = mob.GetFinalStats();
    const float max_health = stats ? stats->max_health : 0.f;
    LOG_WARN("loot", reason + " mob=" + std::string(GetRarityName(mob.GetRarity())) + " " +
                         std::string(GetMobTypeName(mob.GetMobType())) + " id=" + std::to_string(mob.Id()) +
                         " max_health=" + std::to_string(max_health) + " recorded_damage=" +
                         std::to_string(TotalDamageRecorded(mob)) + " damage_sources=" + DamageSummary(mob));
}

std::vector<CPlayer*> FindDefeatCreditPlayers(CGameWorld& world, const CMobBase& mob)
{
    const CGameContext* context = const_cast<CMobBase&>(mob).GameContext();
    std::unordered_map<CPlayer*, float> damage_by_player;
    for (const CDamageData& damage_data : mob.GetDamageData())
    {
        CPlayer* contributor = damage_data.ResolvePlayer(context);
        if (!contributor || !MatchesRewardScope(world, *contributor) || damage_data.m_total_dmg <= 0.f) continue;
        damage_by_player[contributor] += damage_data.m_total_dmg;
    }
    if (damage_by_player.empty()) return {};

    auto damage_for = [&damage_by_player](CPlayer* player) {
        const auto it = damage_by_player.find(player);
        return it == damage_by_player.end() ? 0.f : it->second;
    };
    auto damage_order = [&damage_for](CPlayer* lhs, CPlayer* rhs) {
        const float lhs_damage = damage_for(lhs);
        const float rhs_damage = damage_for(rhs);
        return lhs_damage != rhs_damage ? lhs_damage > rhs_damage : lhs->GetId() < rhs->GetId();
    };

    std::vector<CPlayer*> contributors;
    contributors.reserve(damage_by_player.size());
    for (const auto& [player, damage] : damage_by_player)
    {
        (void)damage;
        contributors.push_back(player);
    }
    std::sort(contributors.begin(), contributors.end(), damage_order);

    CPlayer* top_player = contributors.front();
    std::vector<CPlayer*> squad = SquadMembers(world, *top_player);
    if (squad.size() <= 1) return { top_player };
    if (std::find(squad.begin(), squad.end(), top_player) == squad.end()) squad.push_back(top_player);
    std::sort(squad.begin(), squad.end(), damage_order);
    return squad;
}

std::string JoinGetPlayerNames(const std::vector<CPlayer*>& players)
{
    std::string result;
    for (CPlayer* player : players)
    {
        if (!player) continue;
        if (!result.empty()) result += ", ";
        result += player->GetName();
    }
    if (const size_t separator = result.rfind(", "); separator != std::string::npos)
        result.replace(separator, 2, " and ");
    return result;
}

void ReportMobDefeat(CGameWorld& world, const CMobBase& mob)
{
    CGameContext* context = world.GameContext();
    if (!context || !context->Events().ShouldReportRarity(mob.GetRarity(),
                                                          game_config::min_mob_spawn_report_rarity))
        return;

    std::string action = "has been defeated";
    const std::string credited_players = JoinGetPlayerNames(FindDefeatCreditPlayers(world, mob));
    if (!credited_players.empty()) action += " by " + credited_players;
    context->Events().ReportMob(action, mob.GetRarity(), GetMobName(mob));
}

std::vector<lootable_player> FindLootablePlayers(CGameWorld& world, const CMobBase& mob)
{
    const CGameContext* context = const_cast<CMobBase&>(mob).GameContext();
    const bool above_ultra = IsAboveRarity(mob.GetRarity(), ERarity::Ultra);
    const size_t max_lootable =
        above_ultra ? game_config::max_lootable_player_above_ultra : game_config::max_lootable_players;
    const float min_damage_rate = above_ultra ? game_config::open_loot_min_damage_rate_above_ultra
                                              : game_config::open_loot_min_damage_rate_normal;

    float total_damage = 0.f;
    std::unordered_map<CPlayer*, float> damage_by_player;
    std::vector<CPlayer*> contributors;
    for (const CDamageData& damage_data : mob.GetDamageData())
    {
        CPlayer* contributor = damage_data.ResolvePlayer(context);
        if (!contributor || !MatchesRewardScope(world, *contributor) || !damage_data.MatchesInventoryScope(*contributor) ||
            damage_data.m_total_dmg <= 0.f) continue;
        total_damage += damage_data.m_total_dmg;
        if (!damage_by_player.contains(contributor)) contributors.push_back(contributor);
        damage_by_player[contributor] += damage_data.m_total_dmg;
    }

    for (CPlayer* contributor : contributors)
    {
        for (CPlayer* member : SquadMembers(world, *contributor))
            if (IsActivePlayer(context, member) && MatchesRewardScope(world, *member)) damage_by_player.try_emplace(member, 0.f);
    }

    const SMobStats* stats = mob.GetFinalStats();
    const float max_health = stats ? stats->max_health : 0.f;
    const float min_damage = std::min(total_damage, max_health) * min_damage_rate;

    std::vector<lootable_player> candidates;
    candidates.reserve(damage_by_player.size());
    for (const auto& [player, damage] : damage_by_player)
        candidates.push_back({ player, damage });

    std::unordered_map<std::uint32_t, std::vector<lootable_player*>> squad_damage;
    for (lootable_player& candidate : candidates)
        if (candidate.player) squad_damage[SquadRoot(world, *candidate.player)].push_back(&candidate);

    const float adjustment_range = std::max(0.f, game_config::open_squad_loot_damage_range);
    for (auto& [root_id, members] : squad_damage)
    {
        (void)root_id;
        if (members.size() < 2) continue;

        float minimum = members.front()->damage;
        float maximum = minimum;
        float total = 0.f;
        for (const lootable_player* member : members)
        {
            minimum = std::min(minimum, member->damage);
            maximum = std::max(maximum, member->damage);
            total += member->damage;
        }

        const float average = total / static_cast<float>(members.size());
        const float span = maximum - minimum;
        for (lootable_player* member : members)
        {
            if (span <= std::numeric_limits<float>::epsilon()) member->damage = average;
            else
            {
                const float progress = (member->damage - minimum) / span;
                member->damage = average - adjustment_range + progress * adjustment_range * 2.f;
            }
        }
    }

    std::erase_if(candidates, [min_damage](const lootable_player& candidate) { return candidate.damage < min_damage; });
    std::sort(candidates.begin(), candidates.end(), [](const lootable_player& lhs, const lootable_player& rhs) {
        if (lhs.damage != rhs.damage) return lhs.damage > rhs.damage;
        return (lhs.player ? lhs.player->GetId() : 0) < (rhs.player ? rhs.player->GetId() : 0);
    });
    if (candidates.size() > max_lootable) candidates.resize(max_lootable);
    return candidates;
}

florrbt::Vector2f DropSpreadOffset(size_t index, size_t count)
{
    if (count <= 1) return { 0.f, 0.f };
    const float angle = 2.f * game_config::pi * static_cast<float>(index) / static_cast<float>(count);
    const float radius = std::max(0.f, game_config::open_drop_spread_radius);
    return { std::cos(angle) * radius, std::sin(angle) * radius };
}

// Unique 生物重复抽取 Super 掉落表；缺少该表时返回空结果。
std::vector<SDropRate> RollUniqueSuperRepeatDrops(EMobType mob_type)
{
    std::vector<SDropRate> result;
    if (QueryDropRates(mob_type, ERarity::Super).empty()) return result;

    const int rolls = std::max(0, game_config::unique_repeat_drop_rolls);
    for (int i = 0; i < rolls; ++i)
    {
        std::vector<SDropRate> rolled = RollDrops(mob_type, ERarity::Super);
        result.insert(result.end(), rolled.begin(), rolled.end());
    }
    return result;
}
}

void COpenRewardService::PersonalizeDropsForPlayer(std::vector<SDropRate>& drops, const CPlayer& player)
{
    ConvertDropsToMagicVariants(drops, player);
    if (std::none_of(drops.begin(), drops.end(), [](const SDropRate& drop) {
            return drop.type == EPetalType::PharaohCrown;
        })) return;

    const bool eligible = OwnsPharaohCrownPrerequisites(player);
    bool crown_kept = false;
    std::erase_if(drops, [&](const SDropRate& drop) {
        if (drop.type != EPetalType::PharaohCrown) return false;
        if (!eligible || crown_kept) return true;
        crown_kept = true;
        return false;
    });
    // No inventory grant or early ownership claim here. CDrop::PickUpTo routes
    // Unique rewards through IUniquePetalAccess::ClaimUniquePetal atomically.
}

void COpenRewardService::OnMobSpawned(CGameWorld& world, CMobBase& mob)
{
    if (DefeatRewardsSuppressed(world, mob)) return;
    CGameContext* context = world.GameContext();
    if (!context || !context->Events().ShouldReportRarity(mob.GetRarity(),
                                                          game_config::min_mob_spawn_report_rarity))
        return;
    context->Events().ReportMobSpawn(world, "has spawned", mob.GetRarity(), GetMobName(mob));
}

void COpenRewardService::OnMobDefeated(CGameWorld& world, CMobBase& mob)
{
    if (mob.GetMobType() == EMobType::SummonedBeetle || mob.GetMobType() == EMobType::SummonedSoldierAnt ||
        DefeatRewardsSuppressed(world, mob))
        return;

    ReportMobDefeat(world, mob);

    std::vector<lootable_player> lootable_players = FindLootablePlayers(world, mob);
    const bool log_loot_issues = IsAtLeastRarity(mob.GetRarity(), ERarity::Super);
    if (lootable_players.empty())
    {
        if (log_loot_issues) LogSuperLootIssue(mob, "No lootable players");
        return;
    }

    const bool unique_mob = mob.GetRarity() == ERarity::Unique;
    const std::vector<SDropRate>& rates =
        unique_mob ? QueryDropRates(mob.GetMobType(), ERarity::Super)
                   : QueryDropRates(mob.GetMobType(), mob.GetRarity());
    if (rates.empty())
    {
        if (log_loot_issues) LogSuperLootIssue(mob, "No drop table");
        return;
    }

    for (const lootable_player& lootable : lootable_players)
    {
        if (!lootable.player)
        {
            if (log_loot_issues) LogSuperLootIssue(mob, "Skipped lootable null player");
            continue;
        }

        std::vector<SDropRate> drops =
            unique_mob ? RollUniqueSuperRepeatDrops(mob.GetMobType()) : RollDrops(mob.GetMobType(), mob.GetRarity());
        // 魔法掉落按接收者自身装备个性化，并以其 Orb 为稀有度上限，其他玩家的 Orb 不参与判定。
        PersonalizeDropsForPlayer(drops, *lootable.player);
        if (drops.empty())
        {
            if (log_loot_issues)
                LOG_WARN("loot", "Rolled zero drops mob=" + std::string(GetRarityName(mob.GetRarity())) + " " +
                                     std::string(GetMobTypeName(mob.GetMobType())) + " id=" +
                                     std::to_string(mob.Id()) + " player=" + lootable.player->GetName() + "#" +
                                     std::to_string(lootable.player->GetId()) + " lootables=" +
                                     LootableSummary(lootable_players) + " damage_sources=" + DamageSummary(mob));
            continue;
        }

        // 参与掉落抽取即计入图鉴击杀，不要求最终拾取；Expensive 实体完全不计入图鉴。
        const uint8_t mob_type = static_cast<uint8_t>(mob.GetMobType());
        const uint8_t mob_rarity = static_cast<uint8_t>(mob.GetRarity());
        if (!mob.IsExpensive())
        {
            lootable.player->RecordCodexKill(mob_type, mob_rarity);
            if (CGameContext* context = world.GameContext())
            {
                const auto& codex = lootable.player->GetCodex();
                const uint32_t key = (static_cast<uint32_t>(mob_type) << 8) | static_cast<uint32_t>(mob_rarity);
                const auto count_it = codex.find(key);
                if (count_it != codex.end())
                    context->PlayerUpdates().SendCodexDelta(*lootable.player, mob_type, mob_rarity, count_it->second);
            }
        }

        // 重复抽取结束后，按玩家分别合并 Unique 奖励，再生成实体。
        const auto stacks = florrbt::FinalizeDropStacks(drops, unique_mob);
        for (size_t i = 0; i < stacks.size(); ++i)
        {
            const auto& drop = stacks[i];
            florrbt::Vector2f velocity = mob.m_vel;
            if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y)) velocity = { 0.f, 0.f };
            auto entity = std::make_unique<CDrop>(&world, mob.Pos() + DropSpreadOffset(i, stacks.size()), drop.type,
                                                  drop.rarity, lootable.player->GetId(),
                                                  game_config::default_drop_lifetime, drop.count);
            entity->RestorePlaneState(mob.Plane(), {});
            // 掉落物从死亡位置继承速度并逐步滑向最终落点。
            entity->BeginInertiaDrop(mob.Pos(), velocity, game_config::default_drop_inertia_delay);
            world.InsertEntity(std::move(entity));
        }
        if (log_loot_issues && mob.GetMobType() == EMobType::AntHole)
            LOG_INFO("loot", "Generated AntHole drops mob=" + std::string(GetRarityName(mob.GetRarity())) +
                                 " id=" + std::to_string(mob.Id()) + " player=" + lootable.player->GetName() + "#" +
                                 std::to_string(lootable.player->GetId()) + " drops=" + DropSummary(drops));
    }
}
