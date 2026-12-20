#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
CRockMob::SRockRarityCounts CRockMob::CountExistingRocks(CGameWorld* world)
{
    SRockRarityCounts counts;
    if (!world) return counts;

    world->ForEachEntity([&](CEntity* entity) {
        const auto* mob = dynamic_cast<const CMobBase*>(entity);
        if (!mob || mob->IsMarkedForDes() || mob->IsDead()) return;
        if (mob->GetMobType() != EMobType::Rock) return;

        switch (mob->GetRarity())
        {
        case ERarity::Ultra:
            ++counts.ultra;
            break;
        case ERarity::Super:
            ++counts.super;
            break;
        case ERarity::Eternal:
            ++counts.eternal;
            break;
        default:
            break;
        }
    });
    return counts;
}

void CRockMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("attack_cooldown_timer", m_attack_cooldown_timer);
    writer.Field("attack_flash_timer", m_attack_flash_timer);
}

bool CRockMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_attack_cooldown_timer = FiniteNonNegative(reader.Float("attack_cooldown_timer", m_attack_cooldown_timer));
    m_attack_flash_timer = FiniteNonNegative(reader.Float("attack_flash_timer", m_attack_flash_timer));
    return true;
}

void CRockMob::OnTickActions(float dt)
{
    CAttackableBasicMob::OnTickActions(dt);
    m_attack_cooldown_timer = std::max(0.f, m_attack_cooldown_timer - dt);
    m_attack_flash_timer = std::max(0.f, m_attack_flash_timer - dt);
    m_attacking = m_attack_flash_timer > 0.f;
    m_defending = false;
}

void CRockMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    float old_health = Health();
    CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
    if (old_health > Health() && old_health > 0.f) TryAttack(attacker);
}

bool CRockMob::TryAttack(CEntity*)
{
    if (!GameWorld()) return false;
    SRockAttackProfile profile;
    if (!GetAttackProfile(GetRarity(), profile)) return false;
    if (m_attack_cooldown_timer > 0.f) return false;

    SRockRarityCounts counts = CountExistingRocks(GameWorld());
    int spawn_count = RandomSpawnCount(profile);
    bool spawned = false;
    for (int i = 0; i < spawn_count; ++i)
    {
        ERarity rarity = DowngradeToAllowedRarity(PickSpawnRarity(profile), counts);
        if (TrySpawnRock(rarity))
        {
            IncrementRockCount(counts, rarity);
            spawned = true;
        }
    }

    if (!spawned) return false;
    m_attack_cooldown_timer = profile.cooldown;
    m_attack_flash_timer = std::max(game_config::server_fixed_dt, game_config::mob_rock_attack_flash_duration);
    m_attacking = true;
    return true;
}

bool CRockMob::TrySpawnRock(ERarity rarity)
{
    CGameWorld* world = GameWorld();
    if (!world) return false;

    for (int attempt = 0; attempt < std::max(1, game_config::mob_rock_spawn_position_attempts); ++attempt)
    {
        float angle = GetLimitedRng(-game_config::pi, game_config::pi);
        float distance = GetLimitedRng(0.f, std::max(game_config::entity_collision_epsilon,
                                                     Radius() * game_config::mob_rock_spawn_radius_multiplier));
        florrbt::Vector2f pos = Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * distance;

        auto rock = CreateMob(EMobType::Rock, world, pos, rarity);
        if (!rock) continue;
        rock->SetTeam(Team());
        if (world->CircleBlockedByWall(pos, rock->WallCollisionRadius())) continue;

        return world->InsertEntity(std::move(rock)) != nullptr;
    }
    return false;
}

bool CRockMob::IsHigherRarityThan(const CEntity* other) const
{
    int other_rank = CollisionRarityRank(other);
    return other_rank > 0 && GetRarityValueRank(GetRarity()) > other_rank;
}

} // namespace mob_behavior_detail
