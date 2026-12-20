#include "drop.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../player.h"
#include "petals/petal.h"
#include "flower.h"
#include "../systems/reward_service.h"
#include "../systems/gameplay_events.h"
#include "../../../Shared/petal_card_exp.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
float InitialDropMergeTimer(florrbt::Vector2f pos, int owner_id)
{
    const float interval = std::max(game_config::server_fixed_dt, game_config::default_drop_merge_interval);
    if (interval <= 0.f) return 0.f;

    const float owner = static_cast<float>(owner_id + 1);
    float seed = std::fabs(pos.x) * game_config::default_drop_merge_phase_x_coefficient +
                 std::fabs(pos.y) * game_config::default_drop_merge_phase_y_coefficient +
                 std::fabs(owner) * game_config::default_drop_merge_phase_owner_coefficient;
    float phase = std::fmod(seed, 1.f);
    if (phase < 0.f) phase += 1.f;
    return interval *
           std::clamp(phase, game_config::default_drop_merge_phase_min, game_config::default_drop_merge_phase_max);
}
}

CDrop::CDrop() : CDrop(nullptr, { 0.f, 0.f }, PetalType::None, ERarity::Null, drop_owner_all, 0.f, 0) {}

CDrop::CDrop(CGameWorld* world, florrbt::Vector2f pos, PetalType type, ERarity rarity, int owner_id, float lifetime,
             uint16_t stack_num)
    : CEntity(world, pos.x, pos.y, game_config::default_drop_radius,
              MakeDropEntityType()),
      m_type(type),
      m_owner_id(owner_id), m_stack_num(stack_num), m_merge_timer(InitialDropMergeTimer(pos, owner_id)),
      m_timer(std::max(0.f, lifetime))
{
    InitializeRarity(rarity);
    Health() = 1.f;
    Mass() = game_config::default_drop_mass;
    if (m_owner_id != drop_owner_all && world && world->GameContext())
        for (const auto& player : world->GameContext()->Players())
            if (player && player->IsAuthenticated() && player->GetId() == static_cast<uint32_t>(m_owner_id))
            {
                m_owner_account = player->GetAccountName();
                m_owner_inventory_account = player->GetInventoryAccountName();
                break;
            }
}

void CDrop::BeginInertiaDrop(florrbt::Vector2f center_start, florrbt::Vector2f center_velocity, float delay)
{
    m_inertia_active = true;
    m_inertia_duration = std::max(0.001f, delay);
    m_inertia_elapsed = 0.f;
    m_inertia_target = Pos();
    m_inertia_center_start = center_start;
    m_inertia_center_velocity = center_velocity;
    m_unable_picked_timer = std::max(m_unable_picked_timer, m_inertia_duration);
}

void CDrop::OnTickMotion(float dt)
{
    // 继承速度按时间衰减，掉落物同时从移动中心平滑归位。
    if (m_inertia_active)
    {
        m_inertia_elapsed = std::min(m_inertia_duration, m_inertia_elapsed + dt);
        const float tau = std::max(0.001f, m_inertia_duration);
        const float t = m_inertia_elapsed / tau; // 0..1
        const float drift_t = m_inertia_elapsed;
        // ∫v0(1 - s/τ)ds = v0(t - t²/(2τ))
        const float drift_x = m_inertia_center_velocity.x * (drift_t - drift_t * drift_t / (2.f * tau));
        const float drift_y = m_inertia_center_velocity.y * (drift_t - drift_t * drift_t / (2.f * tau));
        const float center_x = m_inertia_center_start.x + drift_x;
        const float center_y = m_inertia_center_start.y + drift_y;
        const float ease = t * t * (3.f - 2.f * t);
        Pos() = { center_x + (m_inertia_target.x - center_x) * ease,
                  center_y + (m_inertia_target.y - center_y) * ease };
        PrevPos() = Pos();
        if (t >= 1.f)
        {
            Pos() = m_inertia_target;
            PrevPos() = m_inertia_target;
            m_inertia_active = false;
        }
    }
}

void CDrop::OnTickActions(float dt)
{
    if (IsMarkedForDes()) return;
    if (HasPendingReward())
    {
        CompletePendingReward();
        return;
    }

    if (m_type == PetalType::None || GetRarity() == ERarity::Null || m_stack_num == 0)
    {
        MarkForDestroy(EEntityRemovalReason::Despawned);
        return;
    }

    if (m_unable_picked_timer > 0.f) m_unable_picked_timer = std::max(0.f, m_unable_picked_timer - dt);


    if (m_timer <= 0.f)
    {
        MarkForDestroy(EEntityRemovalReason::Expired);
        return;
    }

    m_timer -= dt;
    if (m_timer <= 0.f)
    {
        MarkForDestroy(EEntityRemovalReason::Expired);
        return;
    }

    m_merge_timer -= dt;
    if (m_merge_timer <= 0.f)
    {
        m_merge_timer = std::max(game_config::server_fixed_dt, game_config::default_drop_merge_interval);
        MergeNearbyDrops();
    }
}

bool CDrop::IsOwnedBy(const CPlayer& player) const
{
    return m_owner_id == drop_owner_all || (player.IsAuthenticated() && !m_owner_account.empty() &&
        m_owner_account == player.GetAccountName() && (m_owner_inventory_account.empty() ?
            !player.HasIsolatedInventory() : m_owner_inventory_account == player.GetInventoryAccountName()));
}

bool CDrop::CanBePickedUpBy(const CPlayer& player) const
{
    if (HasPendingReward()) return false;
    if (!player.IsAuthenticated() || player.GetAccountName().empty() ||
        IsMarkedForDes() || m_unable_picked_timer > 0.f || m_timer <= 0.f) return false;
    if (m_type == PetalType::None || GetRarity() == ERarity::Null || m_stack_num == 0) return false;
    return IsOwnedBy(player);
}

bool CDrop::PickUpTo(CPlayer& player)
{
    if (HasPendingReward())
        return player.IsAuthenticated() && player.GetInventoryAccountName() == m_reward_account && CompletePendingReward();
    if (!CanBePickedUpBy(player)) return false;

    if (GetRarity() == ERarity::Unique && !player.HasIsolatedInventory())
    {
        CGameContext* context = GameContext();
        if (!context || !context->UniquePetals().ClaimUniquePetal(player, m_type)) return false;

        player.ObtainPetalCard(static_cast<uint8_t>(m_type), static_cast<uint8_t>(GetRarity()), 1, false);
        MarkForDestroy(EEntityRemovalReason::Consumed);
        return true;
    }

    if (!player.HasIsolatedInventory())
    {
        std::uint64_t sequence = 0;
        if (!CAccountDataStore::GetNextRewardSequence(player.GetInventoryAccountName(), sequence)) return false;
        const SInventoryItem item{static_cast<uint8_t>(m_type), static_cast<uint8_t>(GetRarity()), m_stack_num};
        const auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
        const auto per_card = flower && !flower->IsDead() ? GetPetalCardExpForRarity(GetRarity()) : 0;
        const auto maximum = std::numeric_limits<std::int64_t>::max();
        const std::int64_t experience = per_card > 0 && per_card > maximum / m_stack_num ? maximum : per_card * m_stack_num;
        std::string reward_account = player.GetInventoryAccountName();
        auto result = CRewardService::Grant(player, sequence, std::span(&item, 1), experience);
        if (!result.accepted) return false;
        m_reward_account.swap(reward_account);
        m_reward_sequence = sequence;
        m_reward_experience = experience;
        m_reward_save_generation = result.receipt.save_generation;
        CRewardService::ApplyProgress(player, result);
        return CompletePendingReward();
    }
    if (!player.ObtainPetalCard(static_cast<uint8_t>(m_type), static_cast<uint8_t>(GetRarity()), m_stack_num)) return false;
    CGameContext* context = GameContext();
    if (!player.HasIsolatedInventory() && context && context->Events().ShouldReportRarity(GetRarity(), game_config::min_drop_report_rarity))
    {
        if (const CPetalPrototype* proto = FindPetalPrototype(m_type))
        {
            context->Events().ReportPetal("found", GetRarity(), proto->m_name, player.GetName());
        }
    }
    MarkForDestroy(EEntityRemovalReason::Consumed);
    return true;
}

bool CDrop::RestorePendingReward(std::string account, std::uint64_t sequence, std::int64_t experience)
{
    if (experience < 0 || (sequence == 0) != account.empty() || account.size() > 128 || account.starts_with("@sandbox:") ||
        (sequence && (m_type == PetalType::None || GetRarity() == ERarity::Null || GetRarity() == ERarity::Unique || !m_stack_num))) return false;
    m_reward_account = std::move(account);
    m_reward_sequence = sequence;
    m_reward_experience = experience;
    // Runtime snapshots flush the account store before capture. Their fences
    // are already durable and must not inherit a different store's counter.
    m_reward_save_generation = 0;
    return true;
}

bool CDrop::CompletePendingReward()
{
    if (!HasPendingReward() || IsMarkedForDes()) return false;
    const SInventoryItem item{static_cast<uint8_t>(m_type), static_cast<uint8_t>(GetRarity()), m_stack_num};
    const auto result = CAccountDataStore::GrantReward(m_reward_account, m_reward_sequence, std::span(&item, 1), m_reward_experience);
    // An evicted sequence remains spent. Never issue another grant for this drop.
    const bool expired = result.outcome == ERewardGrantOutcome::OutcomeExpired;
    if (!expired && (!result.accepted || !CAccountDataStore::IsSaveCommitted(result.receipt.save_generation))) return false;
    if (expired && !CAccountDataStore::IsSaveCommitted(m_reward_save_generation)) return false;
    MarkForDestroy(EEntityRemovalReason::Consumed);
    if (auto* context = GameContext())
    {
        SGameplaySubject recipient;
        recipient.progress_scope = m_reward_account;
        CAccountDataStore::GetCharacterId(m_reward_account, recipient.character_id);
        for (const auto& player : context->Players())
            if (player && player->IsAuthenticated() && player->GetInventoryAccountName() == m_reward_account)
            {
                if (const auto* entity = player->GetEntity()) recipient.entity = entity->GetHandle();
                context->PlayerUpdates().QueueInventoryUpdate(*player);
                context->PlayerUpdates().QueueOwnerStateUpdate(*player);
                break;
            }
        if (!expired && GameWorld())
        {
            const auto grant_id = (recipient.character_id.empty() ? m_reward_account : recipient.character_id) + ":" + std::to_string(m_reward_sequence);
            GameWorld()->GameplayEvents().Publish(SItemGranted{std::move(recipient), static_cast<uint8_t>(m_type),
                static_cast<uint8_t>(GetRarity()), m_stack_num, grant_id, "drop"});
        }
        if (!expired && context->Events().ShouldReportRarity(GetRarity(), game_config::min_drop_report_rarity))
            if (const auto* proto = FindPetalPrototype(m_type))
                context->Events().ReportPetal("found", GetRarity(), proto->m_name, m_reward_account);
    }
    return true;
}

void CDrop::MergeNearbyDrops()
{
    if (HasPendingReward()) return;
    CGameWorld* world = GameWorld();
    if (!world || IsMarkedForDes() || m_timer <= 0.f || m_inertia_active || m_unable_picked_timer > 0.f ||
        game_config::default_drop_stack_range <= 0.f) return;

    world->GetSpatialGrid().ForEachInRange(Pos(), game_config::default_drop_stack_range, [this](CEntity* entity) {
        if (!SharesPlane(*entity)) return;
        auto* other = dynamic_cast<CDrop*>(entity);
        if (!other || other == this || other->IsMarkedForDes() || other->HasPendingReward()) return;
        if (other->m_type != m_type || other->GetRarity() != GetRarity()) return;
        if (other->m_timer <= 0.f || other->m_inertia_active || other->m_unable_picked_timer > 0.f) return;
        if ((m_owner_id == drop_owner_all) != (other->m_owner_id == drop_owner_all)) return;
        if (m_owner_id != drop_owner_all && (m_owner_account.empty() || m_owner_account != other->m_owner_account)) return;
        if (m_owner_inventory_account != other->m_owner_inventory_account) return;
        if (other->Id() <= Id()) return;

        uint16_t max_stack = std::numeric_limits<uint16_t>::max();
        if (m_stack_num == max_stack) return;

        uint16_t free_stack = static_cast<uint16_t>(max_stack - m_stack_num);
        uint16_t moved_stack = std::min(free_stack, other->m_stack_num);
        if (moved_stack == 0) return;
        m_timer = std::max(m_timer, other->m_timer);
        m_stack_num = static_cast<uint16_t>(m_stack_num + moved_stack);
        other->m_stack_num = static_cast<uint16_t>(other->m_stack_num - moved_stack);
        if (other->m_stack_num == 0) other->MarkForDestroy(EEntityRemovalReason::Consumed);
    });
}
