#include "ghost_flower.h"
#include "petals/petal.h"
#include "petals/expansion_petals.h"
#include "../controllers/expansion_rules.h"
#include "../controllers/melee_controller.h"

const CGhostFlower* FindGhostOwner(const CEntity* entity)
{
    for (int depth = 0; entity && depth < 8; ++depth)
    {
        if (const auto* ghost = dynamic_cast<const CGhostFlower*>(entity)) return ghost;
        const auto* projectile = dynamic_cast<const CProjectile*>(entity);
        if (!projectile) return nullptr;
        entity = projectile->GetOwner();
    }
    return nullptr;
}

CGhostFlower::CGhostFlower(CGameWorld* world, florrbt::Vector2f pos, float radius, EMobType type,
                         ERarity rarity, const SFlowerStats& stats)
    : CFlower(world, pos, radius, type, rarity, stats)
{
    RestorePlaneState(Plane(), {ghost_detachment_value, EDetachmentPhase::Stable, 0.f});
    SetPetalSlotCapacity(15);
    SetPetalSlotCount(expansion_rules::GhostBasicCount(rarity));
    if (const auto* basic = FindPetalPrototype(EPetalType::Basic))
        for (int slot = 0; slot < static_cast<int>(GetSlots().size()); ++slot)
            LoadPetalSlot(slot, basic, rarity);
    SetDefending(true);
}

void CGhostFlower::SyncPresentation()
{
    const auto action = IsAttacking() ? EEntityAnimation::Attack : IsDefending() ? EEntityAnimation::Guard : EEntityAnimation::Idle;
    if (Presentation().action != action) BeginPresentation(action, 0.f, FacingAngle());
    else SetPresentationAimAngle(FacingAngle());
}

void CGhostFlower::OnTickBegin(float dt)
{
    m_legacy_inventory_layout = false;
    CFlower::OnTickBegin(dt);
    SyncPresentation();
}

void CGhostFlower::SetAttacking(bool value) { CFlower::SetAttacking(value); SyncPresentation(); }
void CGhostFlower::SetDefending(bool value) { CFlower::SetDefending(value); SyncPresentation(); }

void CGhostFlower::OnTakeDamage(float damage, CEntity* attacker, EDamageType type)
{
    if (CanPerceiveGhost(attacker, GetRarity())) CFlower::OnTakeDamage(damage, attacker, type);
}

bool CanPerceiveGhost(const CEntity* observer, ERarity rarity)
{
    for (int depth = 0; observer && depth < 8; ++depth)
    {
        if (const auto* ghost = dynamic_cast<const CMobBase*>(observer); ghost && ghost->GetMobType() == EMobType::Ghost) return true;
        if (const auto* flower = dynamic_cast<const CFlower*>(observer))
        {
            if (flower->Plane() == EWorldPlane::Pallid) return true;
            return CanFlowerAffectGhost(*flower, rarity);
        }
        if (const auto* petal = dynamic_cast<const CPetal*>(observer)) { observer = petal->GetOwner(); continue; }
        if (const auto* shot = dynamic_cast<const CProjectile*>(observer)) { observer = shot->GetOwner(); continue; }
        if (const auto* mob = dynamic_cast<const CMobBase*>(observer))
        {
            if (const auto* ai = dynamic_cast<const CSummonedMeleeController*>(mob->GetController()))
            { observer = ai->GetOwner(mob->GameWorld()); continue; }
        }
        return false;
    }
    return false;
}

bool CanSeeGhost(const CEntity* observer)
{
    // 显示与伤害品质分开：Ghost 视角或任意生效的护目镜都可看见。
    return CanPerceiveGhost(observer,ERarity::Common);
}

