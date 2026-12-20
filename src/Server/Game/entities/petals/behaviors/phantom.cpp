#include "summon_and_healing.h"
#include "../../../gameworld.h"

SPetalStats CPhantomBandageBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats = CBandageBehavior::GetPetalStats(rarity);
    stats.copy = 1;
    stats.health = 1.f;
    stats.damage = 0.f;
    stats.reload = stats.preload = 0.f;
    return stats;
}

void CPhantomBandageBehavior::OnPetalSpawned(CPetal* petal, ERarity, CFlower*)
{
    petal->m_hidden = true;
}

SPetalStats CPhantomFangBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.copy = 1;
    stats.health = 1.f;
    stats.damage = 0.f;
    stats.preload = 2.5f;
    stats.reload = 4.f;
    stats.radius = game_config::WorldUnits(10.f);
    return stats;
}

void CPhantomFangBehavior::OnTick(CPetal* petal, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(petal, flower, GetOrbitDistance(petal, flower),
                             game_config::default_petal_orbit_k, true, dt);
}

SPetalStats CPhantomGlassBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats = CGlassBehavior::GetPetalStats(rarity);
    // “15 * glass_damage”: fifteen times the configured ordinary Glass baseline.
    stats.damage = 15.f * game_config::default_glass_base_damage * GetPetalRarityScale(rarity);
    stats.health = 1.2f * game_config::default_basic_base_health * GetPetalRarityScale(rarity);
    return stats;
}

void CPhantomGlassBehavior::OnPetalHit(CPetal* petal, ERarity, CEntity* target, float& damage)
{
    const auto* world = petal ? petal->GameWorld() : nullptr;
    const auto* flower = petal ? dynamic_cast<const CFlower*>(petal->GetOwner()) : nullptr;
    if (!world || !world->PallidEnabled() || !flower || !target || petal->Plane() != target->Plane())
    {
        damage = 0.f;
        return;
    }
    const float difference = std::max(0.f, flower->Detachment().value - target->Detachment().value);
    damage = petal->m_final_petal_stats.damage * difference;
}
