#include "reward_service.h"
#include "../player.h"
#include "../entities/flower.h"

SRewardGrantResult CRewardService::Grant(CPlayer& player, std::uint64_t sequence,
                                         std::span<const SInventoryItem> items, std::int64_t experience)
{
    if (!player.IsAuthenticated() || player.HasIsolatedInventory()) return {};
    return CAccountDataStore::GrantReward(player.GetInventoryAccountName(), sequence, items, experience);
}

void CRewardService::ApplyProgress(CPlayer& player, const SRewardGrantResult& result)
{
    if (!result.newly_applied) return;
    // Keep subsequent combat XP based on the new progress. Applying a reward must
    // not use the login restore method, which intentionally heals the whole body.
    if (auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity()))
    {
        const bool leveled = flower->m_level != result.receipt.result_level;
        flower->m_level = result.receipt.result_level;
        flower->m_exp = result.receipt.result_exp;
        if (leveled) flower->RebuildFinalStats();
    }
    player.RestoreTalentPoints(result.receipt.result_talent_points);
}
