#include "expansion_petals.h"
#include "../../../../Shared/config/config_registry.h"
#include "../../gameworld.h"
#include "petals_behavior.h"
#include "../expansion_mobs.h"
#include "../../../HotReload/snapshot_archive.h"
#include <array>

namespace
{
using P = EPetalType;
float Scale(ERarity r) { return expansion_logic::Scale(GetLevel(r)); }
ERarity LowerSummonRarity(ERarity rarity, int steps)
{
    constexpr ERarity ranks[]{ERarity::Common, ERarity::Unusual, ERarity::Rare, ERarity::Epic,
        ERarity::Legendary, ERarity::Mythic, ERarity::Ultra, ERarity::Super, ERarity::Eternal, ERarity::Primordial};
    return ranks[std::clamp(GetLevel(rarity) - 1 - steps, 0, 9)];
}
float HealScale(ERarity r) { return expansion_logic::HealingScale(GetLevel(r)); }
float WorldTileSize(const CGameWorld* world)
{
    return world && world->GetMap() ? std::max(1.f,float(world->GetMap()->tile_width)) : game_config::garden_tile_world_size;
}
float LaserLength(const CGameWorld* world)
{
    return WorldTileSize(world) * expansion_petal_config::laser_length_tiles * 1.5f;
}
thread_local bool blood_self_damage = false;
thread_local bool paying_sponge_debt = false;

bool Indestructible(P type)
{
    switch (type)
    {
    case P::Square: case P::Cutter: case P::Sponge: case P::Lotus: case P::Root:
    case P::MagicCotton: case P::NazarAmulet: case P::MechaAntennae: case P::Totem:
    case P::PharaohCrown: case P::ParanormalGoggles: case P::ChampionCrown:
    case P::MysteriousStick: case P::MagicStick: return true;
    default: return false;
    }
}
bool Attachment(P type)
{
    switch (type)
    {
    case P::Square: case P::Cutter: case P::Cotton:
    case P::MagicCotton: case P::MechaAntennae: case P::PharaohCrown:
    case P::ParanormalGoggles: case P::ChampionCrown: return true;
    default: return false;
    }
}
bool FourShot(P type) { return type == P::Peas || type == P::Grapes || type == P::Blueberries; }
bool NonStack(P type)
{
    switch (type)
    {
    case P::Salt: case P::Clover: case P::Cutter: case P::Sponge: case P::Root:
    case P::MysteriousPowder: case P::NazarAmulet: case P::Monstera:
    case P::MechaAntennae: case P::ParanormalGoggles: case P::ChampionCrown:
    case P::PharaohCrown: case P::Poo: return true;
    default: return false;
    }
}
bool DestroysAnkh(EEntityRemovalReason reason)
{
    return reason == EEntityRemovalReason::Defeated || reason == EEntityRemovalReason::Consumed ||
           reason == EEntityRemovalReason::Replaced;
}
bool Selected(const CPetal* p, const CFlower* flower)
{
    if (!p || !flower) return false;
    const CPetal* best = nullptr;
    for (const auto& slot : flower->GetSlots())
    {
        if (!slot.m_available || slot.IsBanned()) continue;
        for (const auto* other : slot.m_p_petals)
        {
            if (!other || other->GetPetalType() != p->GetPetalType() || other->IsMarkedForDes() || other->IsDead()) continue;
            if (!best || GetRaritySortRank(other->GetRarity()) > GetRaritySortRank(best->GetRarity()) ||
                (other->GetRarity() == best->GetRarity() && other->m_slot_index > best->m_slot_index)) best = other;
        }
    }
    return p == best;
}
float Luck(const CFlower* flower)
{
    return flower ? std::max(0.f, flower->EffectivePetalLuck()) : 0.f;
}
void RollDice(CExpansionPetal& petal, float luck)
{
    // 每秒只抽一次伤害结果，命中与展示共同读取这个结果。
    const bool jackpot = expansion_logic::Roll(petal.random_state) < std::clamp(.05f + .04f * luck, 0.f, 1.f);
    petal.runtime_damage_multiplier = jackpot ? 35.f : 1.f;
    petal.roll_a = jackpot ? 6 : expansion_logic::RollFace(petal.random_state);
    petal.BeginPresentation(EEntityAnimation::Idle, 0.f, 0.f, static_cast<std::uint8_t>(petal.roll_a));
}
float MonsteraStrength(const CExpansionPetal& plant, const CFlower& owner, florrbt::Vector2f target)
{
    const float range = WorldTileSize(plant.GameWorld()) * expansion_petal_config::monstera_radius_tiles;
    if (!(range > 0.f)) return 0.f;
    const auto* stats = owner.GetFinalStats();
    // 与普通治疗花瓣一致：施放者治疗/回复倍率各一次，受疗倍率在最终结算时应用。
    return 1.4f * HealScale(plant.GetRarity()) * std::max(0.f, 1.f - Distance(target, plant.Pos()) / range) *
           std::max(0.f, stats->petal_medicine_multiplier) * std::max(0.f, stats->recovery_multiplier);
}

void Exhaust(CPetal* p)
{
    p->Health() = 0.f;
    p->MarkForDestroy(EEntityRemovalReason::Consumed);
    if (auto* f = dynamic_cast<CFlower*>(p->GetOwner())) f->MarkFinalStatsDirty();
}
void Deal(CExpansionPetal* p, CEntity* target, float damage, EDamageType type)
{
    if (!target || target->IsDead() || target->IsMarkedForDes() || !(damage > 0.f)) return;
    target->TakeDamage(damage, GetExpansionPetalDamageOwner(p), type);
}
void PaySpongeDebts(std::vector<SPetalDamageDebt>& debts, CFlower* flower, float dt, bool all)
{
    if (!flower) return;
    std::vector<SPetalDamageDebt> payments;
    for (auto& debt : debts)
    {
        float amount = all ? debt.amount : expansion_logic::ReleaseDebt(debt.amount, debt.seconds, dt);
        if (all) debt.amount = 0.f;
        if (amount > 0.f) payments.push_back({amount, 0.f, debt.type, debt.attacker, debt.nonlethal, debt.max_health_reference});
    }
    std::erase_if(debts, [](const auto& d) { return d.amount <= 0.f; });
    // 先从账本扣除，再进入伤害流水线，避免致死或卸装回调重复还款。
    for (const auto& payment : payments)
    {
        if (flower->IsDead() || flower->IsMarkedForDes()) break;
        CEntity* attacker = flower->GameWorld()->ResolveEntity(payment.attacker);
        const float scaled=payment.max_health_reference>0.f ? payment.amount *
            std::max(0.f,flower->GetFinalStats()->max_health)/payment.max_health_reference : payment.amount;
        const float amount = payment.nonlethal ? std::min(scaled,std::max(0.f,flower->Health()-1.f)) : scaled;
        struct Guard
        {
            bool previous = paying_sponge_debt;
            Guard() { paying_sponge_debt = true; }
            ~Guard() { paying_sponge_debt = previous; }
        } guard;
        flower->ApplyDeferredDamage(amount, attacker, payment.type);
    }
}
void FlushDebt(CExpansionPetal* p, CFlower* flower, float dt, bool all)
{
    if(p) PaySpongeDebts(p->debts,flower,dt,all);
}
void ReturnAnkh(CExpansionPetal* p, CFlower* flower)
{
    if (!p || !flower || p->completed || flower->IsDead() || flower->IsMarkedForDes()) return;
    if (!p->placed_world_ref.HasWorldIdentity() ||
        p->placed_world_ref.world_id != flower->GameWorld()->GetId() ||
        p->placed_world_ref.world_instance_generation != flower->GameWorld()->GetInstanceGeneration()) return;
    p->completed = true;
    const auto destination = flower->GameWorld()->NearestUnblockedPosition(p->phase==0?p->Pos():p->placed_pos, flower->WallCollisionRadius());
    if (!destination) return;
    flower->BeginPresentation(EEntityAnimation::Teleport, .3f);
    flower->Pos() = *destination;
    flower->PrevPos() = *destination;
    flower->m_vel = {};
    flower->SynchronizeEnvironmentAfterDisplacement();
    for (auto& slot : flower->GetSlots()) for (CPetal* other : slot.m_p_petals)
        if (other && other->GetPetalType() == P::Sponge)
            if (auto* sponge = dynamic_cast<CExpansionPetal*>(other)) FlushDebt(sponge, flower, 0.f, true);
}

class CExpansionBehavior final : public CPetalBehavior
{
  public:
    explicit CExpansionBehavior(P type) : type(type) {}
    P type;
    bool IsOpen() const override { return !(FourShot(type) || type == P::Sand || type == P::BloodStinger); }
    bool CountsForPetalLayout(const CPetal* p) const override
    {
        return !Attachment(type) && (!p || !p->m_hidden);
    }
    std::optional<florrbt::Vector2f> GetSlotMotionTarget(CPetal* raw, CFlower* flower,
                                                          float time_offset) const override
    {
        auto* petal = dynamic_cast<CExpansionPetal*>(raw);
        if (!petal || !flower) return std::nullopt;
        if (Attachment(type)) return flower->Pos() + flower->m_vel * time_offset;
        if (type == P::Lotus)
            return GetProjectedOrbitPosition(petal, flower, GetNeutralOrbitDistance(petal, flower), true, time_offset);
        const float reach = GetOrbitDistance(petal, flower);
        auto target = GetProjectedOrbitPosition(petal, flower, reach, IsOpen(), time_offset);
        if (target && type == P::Coral && petal->generation > 0)
        {
            const float angle = 2.f * game_config::pi * static_cast<float>(petal->roll_a) /
                                static_cast<float>(1 << petal->generation);
            *target += florrbt::Vector2f{std::cos(angle), std::sin(angle)} * petal->Radius() * 2.f;
        }
        return target;
    }
    void StepSlotMotionPrediction(CPetal* petal, CFlower* flower, float dt) const override
    {
        if (Attachment(type) && petal && flower)
        {
            petal->m_slot_motion_prediction_position = flower->Pos();
            petal->m_slot_motion_prediction_velocity = flower->m_vel;
            petal->m_slot_motion_prediction_acceleration = {};
            petal->m_slot_motion_prediction_relative_velocity = {};
            petal->m_slot_motion_prediction_relative_acceleration = {};
            petal->m_slot_motion_prediction_initialized = true;
            return;
        }
        CPetalBehavior::StepSlotMotionPrediction(petal, flower, dt);
    }
    float GetSpawnManaCost(ERarity r) const override
    {
        return type == P::Blueberries ? 1.2f * std::pow(2.f, float(GetLevel(r) - 1)) : 0.f;
    }
    SFlowerStats GetStats(ERarity r) const override
    {
        auto s = EmptyFlowerStats();
        const int level = GetLevel(r);
        switch (type)
        {
        case P::Cutter: s.damage = 27.f * HealScale(r); break;
        case P::Clover: s.luck = .1f * level; break;
        case P::Poo: s.detection_multiplier = std::pow(.75f, float(level)); break;
        case P::Sponge: s.max_health_multiplier = level >= 9 ? 1.f : level == 8 ? .75f : .5f; break;
        case P::MysteriousPowder: s.max_velocity = game_config::default_max_velocity * .25f * level; break;
        case P::MechaAntennae: s.horizon = game_config::default_horizon * AntennaeHorizonMultiplier(r) * expansion_petal_config::mecha_antennae_fov_factor; break;
        case P::ParanormalGoggles: s.horizon = -.2f * game_config::default_horizon; break;
        case P::DeadLeaf:
            s.petal_health_multiplier = 1.f + (level < 6 ? 0.f : level == 6 ? .13f : level == 7 ? .3f : level == 8 ? .45f : .6f);
            s.petal_reload_multiplier = 1.05f;
            break;
        default: break;
        }
        return s;
    }
    SFlowerStats GetStatsForSlot(ERarity r, const CPetalSlot* slot, const CFlower* flower) const override
    {
        auto s = GetStats(r);
        if (type == P::Root && slot)
            for (auto* p : slot->m_p_petals)
                if (const auto* e = dynamic_cast<const CExpansionPetal*>(p); e && !e->IsMarkedForDes() && Selected(e, flower))
                    s.armor = 2.5f * HealScale(r) * e->charges;
        return s;
    }
    SPetalStats GetPetalStats(ERarity r) const override
    {
        SPetalStats s;
        s.damage = 10; s.health = 10; s.reload = 2.5f; s.preload = 0.f;
        s.mass = game_config::default_basic_mass;
        s.radius = game_config::default_basic_base_radius;
        s.copy = 1; s.stack = !NonStack(type);
        const int level = GetLevel(r);
        switch (type)
        {
        case P::Square: s.damage = s.health = 0; s.reload = level <= 6 ? 60.f : level == 7 ? 120.f : level == 8 ? 600.f : 3600.f; break;
        case P::Grapes: s.damage = 12; s.health = 20; s.copy = 4; s.reload = 1.5f; break;
        case P::Sand: s.damage = 20; s.health = 5; s.copy = 4; s.reload = 1.5f; break;
        case P::Starfish: s.damage = 5; s.health = 7; s.reload = 1.5f; break;
        case P::Pearl: s.damage = 20; s.health = 50; s.reload = 4; break;
        case P::Jelly: s.reload = 10; s.mass = CHeavyBehavior().GetPetalStats(r).mass * 1.5f; break;
        case P::Claw: s.damage = 5; s.reload = 3.5f; break;
        case P::Shell: s.damage = 5; s.health = 25; s.reload = 3.5f; break;
        case P::Cutter: s.damage = s.health = 0; s.reload = 0; break;
        case P::Sponge: s.damage = s.health = 0; break;
        case P::Fang: s.damage = 15; s.reload = 3.5f; break;
        case P::Peas: s.damage = 60; s.health = 20; s.copy = 4; s.reload = 1.5f; break;
        case P::MysteriousStick: s.damage = s.health = 0; s.reload = 4; break;
        case P::MysteriousPowder: s.damage = 0; s.reload = 4; break;
        case P::Poo: s.damage = s.health = 5; break;
        case P::Lotus: s.damage = s.health = 0; break;
        case P::Cotton: s.damage = 0; s.reload = 1.5f; break;
        case P::DarkMark: s.damage = 0; s.reload = 1; break;
        case P::Rubber: s.damage = 1; s.health = 30; break;
        case P::BloodStinger: s.damage = 100; s.health = float(expansion_logic::BloodCopies(level)); s.copy = expansion_logic::BloodCopies(level); s.reload = 7.5f; break;
        case P::Bur: s.damage = s.health = 5; s.reload = 2; break;
        case P::Root: s.damage = s.health = 0; s.reload = 5; break;
        case P::Ankh: s.damage = 0; s.reload = 256.f / std::pow(2.f, float(level - 1)); break;
        case P::PokerChip: s.damage = 7; s.health = 1; break;
        case P::Card: s.damage = 5; s.health = 30; break;
        case P::PrivetBerry: s.damage = 0; s.health = 1; s.reload = 4.f * std::pow(.7f, float(level - 1)); break;
        case P::Blueberries: s.damage = 120; s.health = 20; s.copy = 4; s.reload = .1f; break;
        case P::MagicCotton: s.damage = s.health = 0; s.reload = 1.5f; break;
        case P::MagicStick: s.damage = s.health = 0; s.reload = 4; break;
        case P::Coral: s.damage = 11; s.health = 1; s.reload = 1.5f; break;
        case P::NazarAmulet: s.damage = s.health = 0; s.reload = 60.f * std::pow(.7f, float(level - 1)); break;
        case P::MechaMissile: s.damage = 35; s.health = 2; s.reload = 1.5f; break;
        case P::Monstera: s.damage = 0; s.health = 75; s.reload = 2.5f; break;
        case P::MechaAntennae: case P::ParanormalGoggles: s.damage = s.health = 0; s.reload = 0; break;
        case P::Laser: s.damage = expansion_petal_config::laser_body_damage; s.health = 10; s.reload = 5; break;
        case P::Domino: s.damage = 1; s.health = 16; s.reload = 1; break;
        case P::PharaohCrown: s.damage = s.health = 0; s.reload = 1; break;
        case P::Totem: s.damage = s.health = 0; break;
        case P::ElectricWeb: s.damage = 0; s.health = 5; s.reload = 3; break;
        case P::Clay: s.damage = 5; s.health = 10; s.reload = 2; break;
        case P::DeadLeaf: s.damage = 16; s.health = 12; s.reload = 1.8f; break;
        case P::Bean: s.damage = 20; s.health = 12; s.reload = 2; break;
        case P::ChampionCrown: s.damage = s.health = 0; s.reload = 0; break;
        default: break;
        }
        s.damage *= Scale(r); s.health *= Scale(r);
        if (type == P::Cotton) s.health = 2.f * HealScale(r);
        if (type == P::Fang) s.health = 1.f;
        if (type == P::Coral || type == P::BloodStinger) s.health = float(s.copy);
        s.preload = s.reload;
        if (type == P::Pearl || FourShot(type) || type == P::MechaMissile || type == P::Ankh ||
            type == P::Monstera || type == P::ElectricWeb || type == P::MagicStick) s.preload = .5f;
        if (type == P::Shell) s.preload = 1.5f;
        if (type == P::MysteriousStick) s.preload = 5.f;
        if (type == P::Blueberries || type == P::MechaMissile) s.preload = 0.f;
        if (type == P::Ankh) { s.preload=s.reload; s.reload=.5f; }
        return s;
    }
    EPetalDamageStage GetFlowerDamageStage() const override
    {
        if (type == P::Sponge) return EPetalDamageStage::Defer;
        if (type == P::Cotton || type == P::Rubber || type == P::Lotus || type == P::MagicCotton) return EPetalDamageStage::Absorb;
        if (type == P::Salt || type == P::MysteriousPowder) return EPetalDamageStage::AfterDamage;
        return EPetalDamageStage::BeforeMitigation;
    }
    int GetFlowerDamagePriority() const override
    {
        if (type == P::TalismanOfEvasion) return -100;
        if (type == P::NazarAmulet) return 100;
        if (type == P::Rubber || type == P::Lotus) return -100;
        return 0;
    }
    EDamageType GetPetalDamageType(const CPetal*) const override
    {
        return type == P::Blueberries ? EDamageType::Lighting : EDamageType::Normal;
    }
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override;
    void OnPetalHit(CPetal*, ERarity, CEntity*, float&) override;
    void OnPetalDamageDealt(CPetal*, ERarity, CFlower*, CEntity*, float, EDamageType) override;
    void OnFlowerKilledEntity(CPetal*, ERarity, CFlower*, CEntity*) override;
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override;
    void OnPetalCleared(CPetal*, ERarity, CFlower*) override;
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override;
    void OnTick(CPetal*, ERarity, CFlower*, float) override;
};

void CExpansionBehavior::OnFlowerTakeDamage(CPetal* raw, ERarity r, CFlower* f, float& dmg, EDamageType kind, CEntity* attacker)
{
    auto* p = dynamic_cast<CExpansionPetal*>(raw);
    if (!p || !f || !(dmg > 0.f) || p->IsMarkedForDes()) return;
    if (NonStack(type) && !Selected(p, f)) return;
    const auto original_kind=kind;
    kind = BaseDamageType(kind);
    if (type == P::TalismanOfEvasion && kind == EDamageType::Normal &&
        expansion_logic::Roll(p->random_state) < .03f * GetLevel(r)) dmg = 0.f;
    if (type == P::NazarAmulet && p->charges > 0)
    {
        dmg *= .02f;
        if (--p->charges == 0) Exhaust(p);
    }
    if (type == P::Cotton || (type == P::Rubber && kind == EDamageType::Lighting))
    {
        const float absorbed = std::min(dmg, std::max(0.f, p->Health()));
        dmg -= absorbed;
        p->Health() -= absorbed;
        if (p->Health() <= 0.f) Exhaust(p);
    }
    if (type == P::Lotus && kind == EDamageType::Poison)
    {
        const float absorbed = std::min(dmg, p->poison_budget);
        p->poison_budget -= absorbed; dmg -= absorbed;
    }
    if (type == P::MagicCotton)
    {
        const float efficiency = .5f * std::pow(1.5f, float(GetLevel(r) - 1));
        const float mana = std::min(std::max(0.f, f->Mana()), dmg / efficiency);
        if (f->TryConsumeMana(mana)) dmg = std::max(0.f, dmg - mana * efficiency);
    }
    if (type == P::Sponge && kind != EDamageType::Poison)
    {
        p->debts.push_back({dmg, 3.f * GetLevel(r), original_kind, attacker ? attacker->GetHandle() : SEntityHandle{},
            blood_self_damage, f->GetFinalStats()->max_health});
        dmg = 0.f;
    }
    if (type == P::MysteriousPowder) Exhaust(p);
    if (type == P::Salt && attacker && attacker != f && !paying_sponge_debt)
    {
        static thread_local bool reflecting = false;
        if (reflecting) return;
        if (auto* projectile = dynamic_cast<CProjectile*>(attacker)) attacker = projectile->GetOwner();
        if (!attacker || attacker == f || attacker->IsDead() || attacker->IsMarkedForDes()) return;
        float reflected = dmg;
        if (auto* mob = dynamic_cast<CMobBase*>(attacker))
        {
            if (dynamic_cast<CFlower*>(mob)) reflected *= .2f;
            else if(const auto* proto=FindMobPrototype(mob->GetMobType()))
            {
                const float actual=proto->BuildStats(mob->GetRarity()).damage;
                if(actual>0.f) reflected*=std::max(0.f,proto->BuildStats(r).damage)/actual;
            }
        }
        reflecting = true;
        attacker->TakeDamage(reflected, f, kind == EDamageType::Normal ? EDamageType::True : kind);
        reflecting = false;
    }
}

void CExpansionBehavior::OnPetalHit(CPetal* raw, ERarity r, CEntity* target, float& damage)
{
    auto* p = dynamic_cast<CExpansionPetal*>(raw);
    auto* f = p ? dynamic_cast<CFlower*>(p->GetOwner()) : nullptr;
    if (!p || !f || !target) return;
    const float TileSize=WorldTileSize(p->GameWorld());
    if (FourShot(type) || type == P::MechaMissile) if (!p->m_thrown) damage *= game_config::default_missile_unfired_damage_multiplier;
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (type == P::Claw && mob)
    {
        if (mob->Health() > .8f * mob->GetFinalStats()->max_health) damage += 100.f * Scale(r) * f->GetFinalStats()->petal_dmg_multiplier;
        if (dynamic_cast<CFlower*>(mob)) damage *= .5f;
    }
    if (type == P::Clay) damage *= expansion_logic::ClayMultiplier(p->distance, TileSize, expansion_petal_config::clay_full_distance_tiles);
    if (type == P::Dice || type == P::Card || type == P::Domino || type == P::Bean || type == P::Coral) damage *= p->runtime_damage_multiplier;
    if (type == P::Jelly)
    {
        for(const auto& hit:p->hit_cooldowns) if(hit.entity.RefersTo(target->GetHandle())) return;
        p->hit_cooldowns.push_back({target->GetHandle(),expansion_petal_config::jelly_contact_cooldown});
        constexpr float force[] = {300,432,675,1083,2700,7500,19200,50700,120000,360000};
        auto direction = target->Pos() - p->Pos();
        if (LengthSq(direction) < .001f) direction = {1,0};
        direction /= Length(direction);
        const float impulse = force[std::clamp(GetLevel(r)-1,0,9)] / std::max(.1f, target->Mass());
        if (!target->IsCollisionPositionLocked())
        {
            if (mob) mob->m_vel += direction * impulse;
            else if (auto* projectile = dynamic_cast<CProjectile*>(target))
            {
                projectile->m_vel += direction * impulse;
                if (auto* thrown = dynamic_cast<CThrownPetal*>(projectile))
                { thrown->m_throw_direction = direction; thrown->m_throw_initial_speed = Length(projectile->m_vel); }
            }
        }
    }
    if (type == P::Grapes && mob && !CheckTeam(f->Team(), mob->Team()))
        mob->AddState(std::make_unique<CPoisonState>(mob, .7f * f->GetFinalStats()->poison_duration_multiplier,
            25.f * Scale(r) / .7f * f->GetFinalStats()->poison_damage_multiplier, r, f));
    if (type == P::Bur && mob)
    {
        const float reduction = 1.5f * Scale(r);
        if (auto* state = mob->FindFirstState<CBurArmorState>())
        { state->reduction = std::max(state->reduction, reduction); state->m_timer = 3.f; }
        else mob->AddState(std::make_unique<CBurArmorState>(mob, reduction, r));
    }
    if (type == P::PrivetBerry && mob)
    {
        const CPoisonState* strongest = nullptr;
        for (const auto* poison : mob->FindStates<CPoisonState>())
            if (poison->IsValid() && (!strongest || strongest->GetBasicDmg() < poison->GetBasicDmg())) strongest = poison;
        if (strongest) Deal(p, mob, strongest->GetBasicDmg() * .2f, EDamageType::Poison);
        Exhaust(p);
    }
}
void CExpansionBehavior::OnPetalDamageDealt(CPetal*, ERarity r, CFlower* f, CEntity* target, float actual, EDamageType)
{
    if (type == P::Fang && f && target && target != f && !CheckTeam(f->Team(), target->Team()) && actual > 0.f)
        f->Heal(actual * .35f / std::pow(std::sqrt(3.f), float(std::max(0, GetLevel(r) - 6))));
}
void CExpansionBehavior::OnFlowerKilledEntity(CPetal* raw, ERarity, CFlower* f, CEntity* target)
{
    if (type != P::Totem || !target || !f || target == f || CheckTeam(target->Team(), f->Team())) return;
    if (auto* p = dynamic_cast<CExpansionPetal*>(raw)) p->healing_stacks.push_back(10.f);
}

void CExpansionBehavior::OnPetalSpawned(CPetal* raw, ERarity r, CFlower* f)
{
    auto* p = dynamic_cast<CExpansionPetal*>(raw);
    if (!p || !f) return;
    const float TileSize=WorldTileSize(p->GameWorld());
    p->random_state = p->Generation() ^ (std::uint64_t(p->Id()+1) << 32) ^ p->GameWorld()->GetInstanceGeneration();
    p->previous_flower_pos = f->Pos(); p->initialized = true;
    p->placed_world_ref = f->GetHandle();
    if(type==P::Square) p->m_hidden=true;
    p->charges = type == P::NazarAmulet ? 3 : 0;
    if (type == P::Dice) RollDice(*p, Luck(f));
    if (type == P::Fang) { p->m_final_petal_stats.health = 1.f; p->Health() = 1.f; }
    if (type == P::Ankh)
    {
        p->phase=0;p->placed_pos=p->Pos();p->placed_world_ref=f->GetHandle();
    }
    if (type == P::Card)
    {
        p->roll_a = std::min(3, int(expansion_logic::Roll(p->random_state) * 4.f));
        p->runtime_damage_multiplier = float(p->roll_a + 1);
        p->runtime_health_multiplier = (30.f - 5.f * p->roll_a) / 30.f;
        p->Health() *= p->runtime_health_multiplier;
        p->BeginPresentation(EEntityAnimation::Idle, 0.f, 0.f, static_cast<std::uint8_t>(p->roll_a));
    }
    if (type == P::Domino)
    {
        p->roll_a = expansion_logic::RollFace(p->random_state);
        p->roll_b = expansion_logic::RollFace(p->random_state);
        p->runtime_damage_multiplier = float(p->roll_a * p->roll_b);
        p->BeginPresentation(EEntityAnimation::Idle, 0.f, 0.f,
                             static_cast<std::uint8_t>(expansion_logic::DominoVariant(p->roll_a, p->roll_b)));
    }
    if (type == P::Bean)
    {
        bool friends = false;
        f->GameWorld()->ForEachEntityInEdgeRange(f->Pos(), TileSize * 8, [&](CEntity* e) {
            if (!f->SharesPlane(*e)) return;
            if (e != f && dynamic_cast<CPlayerFlower*>(e) && !e->IsDead() && !e->IsMarkedForDes() &&
                CheckTeam(f->Team(), e->Team()) && DistanceSq(e->Pos(),f->Pos()) <= TileSize*TileSize*64.f) friends = true;
        });
        p->runtime_damage_multiplier = friends ? 1.f : 1.5f;
        p->BeginPresentation(EEntityAnimation::Idle, 0.f, 0.f, friends ? 0 : 1);
    }
    if (type == P::BloodStinger)
    {
        const float self = expansion_logic::BloodSelfDamage(GetLevel(r), p->m_max_slot_num);
        const bool was_self_damage=blood_self_damage;
        blood_self_damage=true;
        f->TakeDamage(std::min(self, std::max(0.f, f->Health()-1.f)), f, EDamageType::True);
        blood_self_damage=was_self_damage;
    }
    if (type == P::Sponge)
    {
        // 加载完成就发布生命倍率；首笔债务不能引用装备生效前的生命上限。
        // 嵌套在战斗事件内时仍由外层统一提交，不提前打断当前伤害交换。
        CCombatEventScope event(&f->GameWorld()->CombatEvents());
        f->GameWorld()->CombatEvents().Touch(*f);
    }
}

void CExpansionBehavior::OnPetalCleared(CPetal* raw, ERarity, CFlower* f)
{
    auto* p = dynamic_cast<CExpansionPetal*>(raw);
    if (!p) return;
    if (type == P::Sponge)
    {
        if(p->RemovalReason()!=EEntityRemovalReason::OwnerRemoved) FlushDebt(p,f,0.f,true);
        else if(f && !f->IsDead() && !f->IsMarkedForDes() && f->GameWorld() &&
                f->GameWorld()->ResolveEntity(f->GetHandle())==f && !p->debts.empty())
        {
            CCombatEventScope event(&f->GameWorld()->CombatEvents());
            f->MarkFinalStatsDirty();
            f->GameWorld()->CombatEvents().Touch(*f);
            f->AddState(std::make_unique<CSpongeDebtState>(f,p->GetRarity(),std::move(p->debts)));
            p->debts.clear();
        }
        else p->debts.clear();
    }
    if (type == P::Ankh && f && DestroysAnkh(p->RemovalReason())) ReturnAnkh(p, f);
    for (const auto& lease : p->summons)
        if (auto* entity = p->GameWorld()->ResolveEntity(lease.entity)) entity->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    for (const auto& ref : p->granted_petals)
        if (auto* entity = p->GameWorld()->ResolveEntity(ref)) entity->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    p->summons.clear(); p->granted_petals.clear();
    if (f) f->MarkFinalStatsDirty();
}
void CExpansionBehavior::OnPetalDestroyed(CPetal* raw, ERarity, CFlower* f)
{
    if (type == P::Ankh) ReturnAnkh(dynamic_cast<CExpansionPetal*>(raw), f);
}

void TickSummons(CExpansionPetal* p, CFlower* f, float dt)
{
    const float TileSize=WorldTileSize(p->GameWorld());
    for (auto& lease : p->summons)
    {
        CEntity* entity = p->GameWorld()->ResolveEntity(lease.entity);
        if (!entity || entity->IsMarkedForDes() || entity->IsDead()) { lease.seconds = 0; continue; }
        if (lease.seconds >= 0.f) lease.seconds = std::max(0.f, lease.seconds - dt);
        if (lease.seconds == 0.f) entity->MarkForDestroy(EEntityRemovalReason::Expired);
        else if (auto* mob = dynamic_cast<CMobBase*>(entity); mob && mob->GetMobType() == EMobType::SummonedSandstorm)
        {
            auto direction = f->m_vel;
            if (LengthSq(direction) < 1.f) direction = {std::cos(f->FacingAngle()), std::sin(f->FacingAngle())};
            direction /= std::max(.001f, Length(direction));
            const float bend = f->m_defending ? .05f : f->m_attacking ? .9f : .4f;
            const float phase = p->m_lifetime * 2.f + float(entity->Id());
            const auto goal = f->Pos() + direction * TileSize * .6f + florrbt::Vector2f{-direction.y,direction.x} * std::sin(phase) * TileSize * bend;
            mob->m_vel = (goal - mob->Pos()) * 2.f;
        }
    }
    std::erase_if(p->summons, [](const auto& s){ return s.seconds == 0.f; });
}
void SpawnSummon(CExpansionPetal* p, CFlower* f, EMobType type, ERarity r, float lifetime)
{
    const float angle = expansion_logic::Roll(p->random_state) * 2.f * game_config::pi;
    const auto pos = f->Pos() + florrbt::Vector2f{std::cos(angle),std::sin(angle)} * (f->Radius() + p->Radius());
    auto summon = CreateMob(type, f->GameWorld(), pos, r, false, false);
    if (!summon) return;
    summon->SetTeam(f->Team()); summon->AddTag(EEntityTag::NoDefeatRewards);
    if (type == EMobType::Square)
    {
        auto stats = *summon->GetBaseStats(); stats.damage = 0.f;
        summon->RestoreBaseStats(stats);
        summon->SetController(std::make_unique<CRandomWanderController>());
    }
    else
    {
        auto stats = *summon->GetBaseStats(); stats.damage = stats.max_health = 30.f * Scale(r);
        summon->RestoreBaseStats(stats); summon->Health() = stats.max_health;
        auto controller = std::make_unique<CSummonedMeleeController>(f);
        controller->SetLeashEnabled(false);
        summon->SetController(std::move(controller));
        ApplySummonedStatMultipliers(summon.get(), f);
    }
    if (auto* inserted = f->GameWorld()->InsertEntity(std::move(summon))) p->summons.push_back({inserted->GetHandle(),lifetime});
    p->BeginPresentation(EEntityAnimation::Summon, .3f);
}

void TickChampion(CExpansionPetal* p, CFlower* f)
{
    auto* world = f->GameWorld();
    const float TileSize=WorldTileSize(world);
    const float range = std::max(TileSize * 2.f, f->GetFinalStats()->horizon);
    std::vector<CFlower*> recipients;
    world->ForEachEntityInEdgeRange(f->Pos(), range, [&](CEntity* entity) {
        if (!f->SharesPlane(*entity)) return;
        auto* friend_flower = dynamic_cast<CPlayerFlower*>(entity);
        if (friend_flower && !entity->IsDead() && !entity->IsMarkedForDes() && (entity==f || CheckTeam(entity->Team(),f->Team())) &&
            DistanceSq(entity->Pos(),f->Pos()) <= range*range) recipients.push_back(friend_flower);
    });
    std::sort(recipients.begin(), recipients.end(), [f](const auto* a,const auto* b) {
        if (a == f || b == f) return a == f && b != f;
        const float da=DistanceSq(a->Pos(),f->Pos()), db=DistanceSq(b->Pos(),f->Pos());
        return da == db ? a->Id() < b->Id() : da < db;
    });
    if (recipients.size() > 26) recipients.resize(26);
    std::erase_if(p->granted_petals, [&](const auto& ref) {
        auto* extra = dynamic_cast<CExpansionPetal*>(world->ResolveEntity(ref));
        if (!extra || extra->IsMarkedForDes()) return true;
        const auto* recipient = extra->GetOwner();
        if (std::find(recipients.begin(),recipients.end(),recipient) == recipients.end())
        { extra->MarkForDestroy(EEntityRemovalReason::OwnerRemoved); return true; }
        return false;
    });
    const auto* basic = FindPetalPrototype(P::Basic);
    if (!basic) return;
    for (CFlower* recipient : recipients)
    {
        bool has = false;
        for (const auto& ref : p->granted_petals)
            if (auto* extra = dynamic_cast<CExpansionPetal*>(world->ResolveEntity(ref)); extra && extra->GetOwner() == recipient) has = true;
        if (has) continue;
        auto stats = basic->m_p_behavior->GetPetalStats(ERarity::Super);
        NormalizePetalStatsPerCopy(stats); stats.radius *= game_config::default_petal_collision_radius_multiplier;
        const auto position = FindEmergencePosition(*world, recipient->Pos(), stats.radius, TileSize, recipient->Plane());
        if (!position) continue;
        auto extra = std::make_unique<CExpansionPetal>(stats.radius,recipient,-1,stats,P::Basic);
        extra->InitializeRarity(ERarity::Super); extra->damage_owner_ref = f->GetHandle(); extra->lease_owner_ref = p->GetHandle();
        extra->SkipWorldTick() = false; extra->m_max_slot_num = 1; extra->SetTeam(recipient->Team());
        // 授予的 Basic 先在合法随机点潜地一秒，再从该点加入受赠者轨道。
        extra->Pos() = *position; extra->PrevPos() = *position;
        extra->phase = 3; extra->action_timer = 1.f; extra->m_hidden = true;
        extra->BeginPresentation(EEntityAnimation::Burrow, 1.f);
        if (auto* inserted = world->InsertEntity(std::move(extra))) p->granted_petals.push_back(inserted->GetHandle());
    }
}

void CExpansionBehavior::OnTick(CPetal* raw, ERarity r, CFlower* f, float dt)
{
    auto* p = dynamic_cast<CExpansionPetal*>(raw);
    if (!p || !f || !f->GameWorld() || !(dt > 0.f) || !std::isfinite(dt) || p->IsMarkedForDes()) return;
    const float TileSize=WorldTileSize(p->GameWorld());
    if (NonStack(type) && p->SkipWorldTick() && !Selected(p,f)) return;
    const int level = GetLevel(r);
    p->action_timer += dt;
    if (type == P::Dice)
        while (p->action_timer >= 1.f) { p->action_timer -= 1.f; RollDice(*p, Luck(f)); }
    if (type == P::Lotus) p->poison_budget = 14.f * Scale(r) * dt;
    if (type == P::Sponge) FlushDebt(p,f,dt,false);
    if (type == P::Clay)
    {
        if (p->initialized) p->distance += Length(f->Pos() - p->previous_flower_pos);
        p->previous_flower_pos = f->Pos(); p->initialized = true;
        p->Radius() = p->m_base_petal_stats.radius * std::sqrt(expansion_logic::ClayMultiplier(p->distance,TileSize,expansion_petal_config::clay_full_distance_tiles));
    }
    if (type == P::Root && p->action_timer >= 2.f)
    {
        p->charges = std::min(10,p->charges + int(p->action_timer / 2.f)); p->action_timer = std::fmod(p->action_timer,2.f);
        f->MarkFinalStatsDirty();
    }
    if (type == P::Starfish && f->Health() < .75f * f->GetFinalStats()->max_health)
        f->Heal(std::min(.75f * f->GetFinalStats()->max_health - f->Health(), 2.25f * HealScale(r) * dt * f->GetFinalStats()->recovery_multiplier));
    if (type == P::Totem)
    {
        float time = 0.f;
        for (float& remaining : p->healing_stacks) { time += std::min(remaining,dt); remaining -= dt; }
        std::erase_if(p->healing_stacks,[](float t){return t<=0.f;});
        f->Heal(HealScale(r) * time * f->GetFinalStats()->recovery_multiplier);
    }
    if (type == P::MysteriousPowder)
    {
        bool threat = false;
        f->GameWorld()->ForEachEntityInEdgeRange(f->Pos(),TileSize*expansion_petal_config::powder_threat_radius_tiles,[&](CEntity* e){
            if (!f->SharesPlane(*e)) return;
            auto* mob=dynamic_cast<CMobBase*>(e);
            if(mob && !dynamic_cast<CFlower*>(mob) && !mob->IsDead() && !mob->IsMarkedForDes() &&
                !CheckTeam(f->Team(),mob->Team()) && GetLevel(mob->GetRarity())>std::max(1,level-2)) threat=true;
        });
        if(threat) { Exhaust(p); return; }
    }
    if(type==P::Square || type==P::MysteriousStick || type==P::MagicStick)
    {
        const bool had_summons = !p->summons.empty();
        TickSummons(p,f,dt);
        if (had_summons && p->summons.empty()) p->action_timer=0;
        if (type==P::Square && p->summons.empty() && (p->phase==0 || p->action_timer>=GetPetalStats(r).reload))
        { SpawnSummon(p,f,EMobType::Square,r,-1.f); p->phase=1; p->action_timer=0; }
        if(type==P::MysteriousStick && p->summons.empty() && (p->phase==0 || p->action_timer>=4.f))
        {
            for(int i=0;i<4;++i) SpawnSummon(p,f,EMobType::SummonedSandstorm,LowerSummonRarity(r,1),20.f);
            p->phase=1; p->action_timer=0;
        }
        size_t magic_count=0;
        if(type==P::MagicStick)
            for(const auto& slot:f->GetSlots()) for(const auto* other:slot.m_p_petals)
                if(const auto* stick=dynamic_cast<const CExpansionPetal*>(other); stick && stick->GetPetalType()==P::MagicStick && !stick->IsMarkedForDes())
                    for(const auto& lease:stick->summons)
                        if(auto* entity=f->GameWorld()->ResolveEntity(lease.entity); entity && !entity->IsDead() && !entity->IsMarkedForDes()) ++magic_count;
        if(type==P::MagicStick && (p->phase==0 || p->action_timer>=4.f) && magic_count<10 &&
            f->TryConsumeMana(20.f * std::pow(2.f,float(level-1))))
        { SpawnSummon(p,f,EMobType::SummonedSandstorm,LowerSummonRarity(r,1),20.f); p->phase=1; p->action_timer=0; }
    }
    if(type==P::PharaohCrown)
    {
        while(p->action_timer>=1.f)
        {
            p->action_timer-=1.f;
            const auto summon_rarity=static_cast<ERarity>(expansion_logic::PharaohSummonLevel(level));
            const auto* prototype=FindMobPrototype(EMobType::SummonedMummy);
            const auto position=prototype ? FindEmergencePosition(*f->GameWorld(),f->Pos(),prototype->BuildStats(summon_rarity).radius,TileSize,f->Plane()) : std::nullopt;
            auto beetle=position ? CreateDyingBandageBeetle(*f->GameWorld(),*position,summon_rarity,f->GetHandle(),true) : nullptr;
            if(beetle) f->GameWorld()->InsertEntity(std::move(beetle));
            p->BeginPresentation(EEntityAnimation::Summon,.3f);
        }
    }
    if(type==P::ChampionCrown && p->action_timer>=.25f) { TickChampion(p,f); p->action_timer=0; }
    if(type==P::DarkMark)
    {
        auto* corpse=dynamic_cast<CPlayerFlower*>(f->GameWorld()->ResolveEntity(p->m_target_ref));
        if(!corpse || !corpse->m_is_dead || corpse->IsMarkedForDes())
        {
            p->m_target_ref={}; p->pulse_timer=0;
            corpse=dynamic_cast<CPlayerFlower*>(f->GameWorld()->FindClosestEntity(p->Pos(),TileSize,[&](const CEntity* e){
                const auto* c=dynamic_cast<const CPlayerFlower*>(e); return c && c!=f && c->m_is_dead && !c->IsMarkedForDes();
            }));
            if(corpse) p->m_target_ref=corpse->GetHandle();
        }
        if(corpse)
        {
            p->m_vel=(corpse->Pos()-p->Pos())*12.f;
            if(DistanceSq(p->Pos(),corpse->Pos()) <= (p->Radius()+corpse->Radius())*(p->Radius()+corpse->Radius()))
            {
                p->pulse_timer+=dt;
                const float seconds=level<7 ? 960.f/std::pow(2.f,float(level-1)) : level==7 ? 10.f : level==8 ? 4.f : 2.f;
                if(p->pulse_timer>=seconds && !p->completed)
                {
                    p->completed=true;
                    if(!f->TryCompleteDarkMark(*corpse,r)) p->completed=false;
                    else Exhaust(p);
                }
            }
            return;
        }
    }
    if(type==P::Shell)
    {
        auto* target=dynamic_cast<CFlower*>(f->GameWorld()->FindClosestEntity(p->Pos(),TileSize,[&](const CEntity* e){
            const auto* friend_flower=dynamic_cast<const CFlower*>(e);
            return friend_flower && !e->IsDead() && !e->IsMarkedForDes() && (e==f || CheckTeam(e->Team(),f->Team())) &&
                friend_flower->GetShield()<friend_flower->GetFinalStats()->max_health;
        }));
        if(target && p->action_timer>=.25f)
        {
            AdvanceAttractionMotion(p,target,.3f,dt,!p->m_target_ref.RefersTo(target->GetHandle()));
            p->m_target_ref=target->GetHandle();
            if(p->IsCollision(*target)) { target->GrantShield(7.f*HealScale(r)); Exhaust(p); }
            return;
        }
    }
    if(type==P::Ankh)
    {
        // 兼容旧快照中已经脱槽的锚点：重新占位，或撤销同槽的多余旧实例。
        if(p->phase!=0 && p->m_slot_index>=0 && p->m_slot_index<static_cast<int>(f->GetSlots().size())){
            auto& slot=f->GetSlots()[p->m_slot_index];
            if(slot.m_p_proto && slot.m_p_proto->m_type==P::Ankh && !slot.m_p_petals.empty() &&
                (!p->slot_epoch || p->slot_epoch==slot.GetLifecycleEpoch())){
                if(slot.m_p_petals[0] && slot.m_p_petals[0]!=p){p->MarkForDestroy(EEntityRemovalReason::Transformed);return;}
                const bool restored=slot.m_p_petals[0]!=p;
                slot.m_p_petals[0]=p;slot.NormalizeRuntimeState();slot.m_reload_timers[0]=0.f;
                slot.m_reload_durations[0]=0.f;slot.m_bonus_active[0]=true;
                p->slot_epoch=slot.GetLifecycleEpoch();p->m_copy_index=0;p->m_max_slot_num=1;p->m_detach_from_slot=false;
                if(restored)f->MarkFinalStatsDirty();
            }
        }
        if(p->phase==0 && f->m_attacking) {
            p->phase=1;p->placed_world_ref=f->GetHandle();p->placed_pos=p->Pos();
            p->BeginThrow({1.f,0.f},0.f,.4f,false,true,false);p->m_detach_from_slot=false;
        }
        if(p->phase!=0) { p->m_vel={};p->Pos()=p->placed_pos;return; }
    }
    if(type==P::Pearl)
    {
        if(p->phase==0 && f->m_attacking && p->action_timer>=.5f)
        {
            p->phase=1; p->placed_pos=p->Pos(); p->placed_world_ref=f->GetHandle();
            p->BeginThrow(GetPetalThrowDirection(p,f),TileSize*1.5f,.4f,false,false);
            p->BeginPresentation(EEntityAnimation::Attack,.4f);
        }
        if(type==P::Pearl && p->phase==1 && !f->m_attacking)
        {
            p->phase=2; p->m_thrown=false;
        }
        if(p->phase==1)
        {
            // 持续攻击时保持放置；超距只追回一格边缘，不因此重新进入轨道。
            if(type==P::Pearl)
            {
                const auto delta=p->Pos()-f->Pos(); const float distance=Length(delta);
                if(distance>TileSize)
                {
                    p->m_thrown=false;
                    const float step=std::min(distance-TileSize,TileSize*1.5f*dt);
                    p->m_vel=delta*(-step/(distance*dt));
                }
                else if(!p->m_thrown) p->m_vel={};
            }
            p->placed_pos=p->Pos(); return;
        }
        if(p->phase==2)
        {
            MovePetalToOrbit(p,f,GetNeutralOrbitDistance(p,f),game_config::default_petal_orbit_k*2.f,true);
            if(const auto point=GetGlobalOrbitPosition(p,f,GetNeutralOrbitDistance(p,f),true);
                point && DistanceSq(p->Pos(),*point)<=std::pow(std::max(1.f,p->Radius()),2.f))
            { p->phase=0; p->action_timer=0.f; }
            return;
        }
    }
    if(FourShot(type) || type==P::MechaMissile)
    {
        if(type==P::MechaMissile)
        {
            const auto direction=p->m_thrown ? p->m_throw_direction : GetPetalThrowDirection(p,f);
            p->FacingAngle()=std::atan2(direction.y,direction.x); p->HasFacing()=true;
        }
        if(p->m_thrown)
        {
            if(type==P::MechaMissile)
            {
                bool guided=false;
                for(const auto& slot:f->GetSlots())
                    if(slot.m_available && !slot.IsBanned() && slot.m_p_proto && slot.m_p_proto->m_type==P::MechaAntennae &&
                        GetLevel(slot.m_stored_rarity)>=level && slot.GetBonusCopyCount(f)>0) guided=true;
                if(guided)
                {
                    CEntity* target=FindClosestTarget(p,f,p->Pos(),TileSize*expansion_petal_config::mecha_missile_target_tiles,[&](const CEntity* e){ return IsValidPetalEnemyTarget(p,f,e); });
                    if(target)
                    {
                        const auto delta=target->Pos()-p->Pos();
                        const float desired=std::atan2(delta.y,delta.x), current=std::atan2(p->m_throw_direction.y,p->m_throw_direction.x);
                        const float max_turn=expansion_petal_config::mecha_missile_turn_speed*dt;
                        const float turn=std::clamp(std::remainder(desired-current,2.f*game_config::pi),-max_turn,max_turn);
                        p->m_throw_direction={std::cos(current+turn),std::sin(current+turn)};
                        p->m_vel=p->m_throw_direction*p->m_throw_initial_speed;
                        p->FacingAngle()=current+turn;
                    }
                }
            }
            if(p->m_throw_age>=game_config::default_missile_lifetime) Exhaust(p);
            return;
        }
        const float arm_time=type==P::MechaMissile || type==P::Blueberries ? 0.f : .5f;
        if(f->m_attacking && p->action_timer>=arm_time)
        {
            auto direction=GetPetalThrowDirection(p,f);
            if(FourShot(type))
            {
                const int copies=std::max(1,p->m_max_slot_num);
                const float a=float(p->m_copy_index%copies)*2.f*game_config::pi/float(copies);
                direction={std::cos(a),std::sin(a)};
            }
            const float speed_scale=type==P::MechaMissile ? .25f : 1.f;
            p->BeginThrow(direction,std::max(game_config::default_max_velocity,f->GetFinalStats()->max_velocity)*game_config::default_missile_speed_multiplier*speed_scale,0,false,true,false);
            p->m_detach_from_slot=true; p->BeginPresentation(EEntityAnimation::Attack,.3f); return;
        }
    }
    if(type==P::Monstera || type==P::ElectricWeb)
    {
        if(!p->m_thrown && (f->m_attacking || f->m_defending) && p->action_timer>=.5f)
        {
            p->BeginThrow(GetPetalThrowDirection(p,f),f->GetFinalStats()->max_velocity*(f->m_attacking?2.f:.5f),.5f,false,true);
            p->m_detach_from_slot=true; p->phase=1;
        }
        if(p->m_thrown || type==P::Monstera)
        {
            if(type==P::ElectricWeb && p->phase!=2) return;
            if(type==P::Monstera && p->m_throw_age>=expansion_petal_config::monstera_lifetime) { Exhaust(p); return; }
            p->pulse_timer+=type==P::ElectricWeb ? std::min(dt,std::max(0.f,p->m_timer)) : dt;
            while(p->pulse_timer>=.25f)
            {
                p->pulse_timer-=.25f;
                const float range=type==P::Monstera ? TileSize*expansion_petal_config::monstera_radius_tiles : WebRadius(r);
                f->GameWorld()->ForEachEntityInEdgeRange(p->Pos(),range,[&](CEntity* e){
                    if(!p->SharesPlane(*e))return;
                    auto* mob=dynamic_cast<CMobBase*>(e);
                    if(!mob || e->IsDead() || e->IsMarkedForDes()) return;
                    if(type==P::Monstera)
                    {
                        auto* friend_flower=dynamic_cast<CFlower*>(mob);
                        if(!friend_flower || (e!=f && !CheckTeam(e->Team(),f->Team()))) return;
                        const float strength=MonsteraStrength(*p,*f,e->Pos());
                        bool strongest=true;
                        f->GameWorld()->ForEachEntityInEdgeRange(e->Pos(),range,[&](CEntity* other){
                            if(!e->SharesPlane(*other))return;
                            auto* plant=dynamic_cast<CExpansionPetal*>(other);
                            if(!plant || plant==p || plant->GetPetalType()!=P::Monstera || plant->IsDead() || plant->IsMarkedForDes() ||
                                (plant->GetOwner()!=e && !CheckTeam(plant->Team(),e->Team()))) return;
                            const auto* other_owner=dynamic_cast<const CFlower*>(plant->GetOwner());
                            if(!other_owner || other_owner->IsDead() || other_owner->IsMarkedForDes()) return;
                            const float other_strength=MonsteraStrength(*plant,*other_owner,e->Pos());
                            if(other_strength>strength || (other_strength==strength && plant->Id()<p->Id())) strongest=false;
                        });
                        if(strongest) HealMob(friend_flower,strength*.25f);
                    }
                    else if(!CheckTeam(e->Team(),f->Team()))
                    {
                        const bool spider=mob->GetMobType()==EMobType::Spider || mob->GetMobType()==EMobType::HelSpider ||
                                          mob->GetMobType()==EMobType::MechaSpider;
                        // 蜘蛛保留蛛网减速豁免，但电伤仍走同一伤害流水线。
                        if(!spider) mob->AddState(std::make_unique<CWebSpeedReduceState>(mob,.3f,std::min(1.f,WebDesiredSpeedMultiplier(r)+expansion_petal_config::electric_web_slow_relief),game_config::mob_player_flower_mass));
                        Deal(p,mob,5.f*Scale(r)*.25f,EDamageType::Lighting);
                    }
                });
            }
            if(type==P::ElectricWeb)
            {
                p->m_timer=std::max(0.f,p->m_timer-dt);
                if(p->m_timer==0.f) Exhaust(p);
            }
            if(p->m_thrown) return;
        }
    }
    if(type==P::Laser)
    {
        const auto direction=GetPetalThrowDirection(p,f);
        const float length=LaserLength(p->GameWorld());
        p->FacingAngle()=std::atan2(direction.y,direction.x); p->HasFacing()=true;
        f->GameWorld()->ForEachEntityInEdgeRange(p->Pos(),length,[&](CEntity* e){
            if(!p->SharesPlane(*e))return;
            if(!IsValidPetalEnemyTarget(p,f,e)) return;
            const auto offset=e->Pos()-p->Pos(); const float t=std::clamp(offset.x*direction.x+offset.y*direction.y,0.f,length);
            const auto nearest=p->Pos()+direction*t;
            if(DistanceSq(e->Pos(),nearest)<=std::pow(e->Radius()+game_config::WorldUnits(3.f),2.f) &&
               (p->Plane() == EWorldPlane::Pallid || !f->GameWorld()->SegmentBlockedByWall(p->Pos(),nearest)))
                Deal(p,e,50.f*Scale(r)*dt*f->GetFinalStats()->petal_dmg_multiplier,EDamageType::Lighting);
        });
    }
    if(Attachment(type))
    { p->Pos()=f->Pos(); p->m_vel={}; return; }
    if(type==P::Lotus)
    { MovePetalToOrbit(p,f,GetNeutralOrbitDistance(p,f),game_config::default_petal_orbit_k,true); return; }
    const float reach=GetOrbitDistance(p,f);
    if(type==P::Coral && p->generation>0)
    {
        if(auto point=GetGlobalOrbitPosition(p,f,reach,true))
        {
            const float angle=2.f*game_config::pi*float(p->roll_a)/float(1<<p->generation);
            *point+=florrbt::Vector2f{std::cos(angle),std::sin(angle)}*p->Radius()*2.f;
            MovePetalToOrbitPointAndAttract(p,f,*point,reach,game_config::default_petal_orbit_k,dt);
        }
        return;
    }
    MovePetalToOrbitAndAttract(p,f,reach,game_config::default_petal_orbit_k,IsOpen(),dt);
}
}

CSpongeDebtState::CSpongeDebtState(CMobBase* owner,ERarity rarity,std::vector<SPetalDamageDebt> debts)
    : CState(owner,endless,rarity,EStateType::None),m_debts(std::move(debts)) {}

void CSpongeDebtState::Tick(float dt)
{
    auto* flower=dynamic_cast<CFlower*>(ResolveOwner());
    if(!flower || flower->IsDead() || flower->IsMarkedForDes())
    { m_debts.clear(); m_timer=0.f; return; }
    if(!(dt>0.f) || !std::isfinite(dt)) return;
    CCombatEventScope event(&flower->GameWorld()->CombatEvents());
    flower->GameWorld()->CombatEvents().Touch(*flower);
    PaySpongeDebts(m_debts,flower,dt,false);
    if(flower->IsDead() || flower->IsMarkedForDes()) m_debts.clear();
    if(m_debts.empty()) m_timer=0.f;
}
void CSpongeDebtState::RemapTransferredReferences(TEntityHandleRemap mapping) noexcept
{
    for(auto& debt:m_debts) debt.attacker=RemapTransferredHandle(debt.attacker,mapping);
}

bool CExpansionPetal::IsDead() const
{
    if(lease_owner_ref.IsValid() && phase==3) return false;
    if(GetPetalType()==P::ElectricWeb && phase==2) return false;
    return Indestructible(GetPetalType()) ? false : CPetal::IsDead();
}
bool CExpansionPetal::CanCollide() const
{
    if(GetPetalType()==P::ElectricWeb && phase==2) return false;
    return !Indestructible(GetPetalType()) && GetPetalType()!=P::Cotton && CThrownPetal::CanCollide();
}
bool CExpansionPetal::IsVisible() const { return !m_hidden && !IsMarkedForDes(); }
bool CExpansionPetal::CollidesWithWalls() const
{
    if(GetPetalType()==P::ElectricWeb && phase==2) return false;
    return GetPetalType()==P::Pearl || GetPetalType()==P::Ankh || m_thrown;
}
void CExpansionPetal::OnTickActions(float dt)
{
    // 区域寿命先结算最后一段作用时间，再过期，避免丢失最后一次脉冲。
    const bool web_field=GetPetalType()==P::ElectricWeb && phase==2;
    const float field_timer=m_timer;
    if(web_field) m_timer=0.f;
    CThrownPetal::OnTickActions(dt);
    if(GetPetalType()==P::Fang)
    {
        m_final_petal_stats.health=1.f;
        Health()=std::min(1.f,Health());
    }
    if(web_field) m_timer=field_timer;
    if(IsMarkedForDes()) return;
    auto* flower=dynamic_cast<CFlower*>(GetOwner());
    if(!flower) return;
    if(slot_epoch && m_slot_index>=0)
    {
        const auto& slots=flower->GetSlots();
        if(m_slot_index>=static_cast<int>(slots.size()) || slots[m_slot_index].GetLifecycleEpoch()!=slot_epoch ||
            !slots[m_slot_index].m_available || slots[m_slot_index].IsBanned())
        { MarkForDestroy(EEntityRemovalReason::Replaced); return; }
    }
    if(GetPetalType()==P::Jelly)
    {
        for(auto& hit:hit_cooldowns) hit.seconds-=dt;
        std::erase_if(hit_cooldowns,[](const auto& hit){ return hit.seconds<=0.f; });
    }
    if(IsDead()) { MarkForDestroy(EEntityRemovalReason::Defeated); return; }
    if(lease_owner_ref.IsValid())
    {
        CEntity* lease=GameWorld()->ResolveEntity(lease_owner_ref);
        CEntity* credit=GameWorld()->ResolveEntity(damage_owner_ref);
        if(!lease || lease->IsMarkedForDes() || !credit || credit->IsDead() || credit->IsMarkedForDes())
        { MarkForDestroy(EEntityRemovalReason::OwnerRemoved); return; }
        if(phase==3)
        {
            action_timer-=dt;
            if(action_timer>0.f) return;
            phase=0; action_timer=0.f; m_hidden=false; Health()=m_final_petal_stats.health;
            PrevPos()=Pos(); BeginPresentation(EEntityAnimation::Emerge,.3f);
        }
        const float angle=flower->GetPetalRotationAngle();
        const float radius=GetOrbitDistance(this,flower);
        m_vel=(flower->Pos()+florrbt::Vector2f{std::cos(angle),std::sin(angle)}*radius-Pos())*game_config::default_petal_orbit_k;
    }
    else if(!SkipWorldTick())
    {
        const auto* proto=FindPetalPrototype(GetPetalType());
        if(proto && proto->m_p_behavior) proto->m_p_behavior->OnTick(this,GetRarity(),flower,dt);
    }
}
void CExpansionPetal::OnTickMotion(float dt)
{
    CThrownPetal::OnTickMotion(dt);
    if(GetPetalType()==P::Laser || GetPetalType()==P::MechaMissile)
        if(auto* flower=dynamic_cast<CFlower*>(GetOwner()))
        {
            const auto direction=GetPetalType()==P::MechaMissile && m_thrown ? m_throw_direction : GetPetalThrowDirection(this,flower);
            FacingAngle()=std::atan2(direction.y,direction.x); HasFacing()=true;
        }
}
void CExpansionPetal::OnThrowStopped()
{
    if(GetPetalType()!=P::ElectricWeb || phase==2) return;
    phase=2; Health()=0.f; m_vel={}; m_timer=10.f;
    BeginPresentation(EEntityAnimation::Guard,10.f);
}
void CExpansionPetal::OnTakeDamage(float damage, CEntity* attacker, EDamageType kind)
{
    if(lease_owner_ref.IsValid() && phase==3) return;
    if(GetPetalType()==P::ElectricWeb && phase==2) return;
    if(Indestructible(GetPetalType())) return;
    if(GetPetalType()==P::PokerChip && BaseDamageType(kind)==EDamageType::Normal)
    {
        const auto* f=dynamic_cast<CFlower*>(GetOwner());
        if(expansion_logic::Roll(random_state)<expansion_logic::LuckyProbability(.9f,Luck(f),expansion_petal_config::poker_chip_luck_bonus_per_point)) return;
    }
    if(GetPetalType()==P::Coral && damage>0.f && generation<2 && !completed && !IsMarkedForDes())
    {
        completed=true;
        if(auto* f=dynamic_cast<CFlower*>(GetOwner()); f && !f->IsDead() && !f->IsMarkedForDes())
        {
            for(int side:{-1,1})
            {
                auto stats=m_base_petal_stats; stats.radius*=.72f;
                auto child=std::make_unique<CExpansionPetal>(stats.radius,f,m_slot_index,stats,P::Coral);
                child->InitializeRarity(GetRarity()); child->MarkExpensive(IsExpensive()); child->m_copy_index=m_copy_index;
                child->generation=generation+1; child->runtime_damage_multiplier=runtime_damage_multiplier*.5f;
                child->roll_a=roll_a*2+(side>0?1:0);
                child->slot_epoch=slot_epoch;
                child->Pos()=Pos()+florrbt::Vector2f{float(side)*stats.radius,0}; child->PrevPos()=child->Pos();
                child->SetTeam(Team()); child->SkipWorldTick()=false;
                GameWorld()->InsertEntity(std::move(child));
            }
        }
    }
    CPetal::OnTakeDamage(damage,attacker,kind);
    if(GetPetalType()==P::ElectricWeb && Health()<=0.f)
    {
        BeginThrow({1.f,0.f},0.f,.01f,false,true);
        m_detach_from_slot=true; OnThrowStopped();
    }
    if(lease_owner_ref.IsValid() && Health()<=0.f)
    {
        phase=3; action_timer=m_final_petal_stats.reload; m_hidden=true; m_vel={};
    }
}
void CExpansionPetal::OnBeforeRemoved(EEntityRemovalReason reason)
{
    if(GetPetalType()==P::Ankh && DestroysAnkh(reason))
        ReturnAnkh(this,dynamic_cast<CFlower*>(GetOwner()));
    CPetal::OnBeforeRemoved(reason);
}
void CExpansionPetal::RemapTransferredReferences(TEntityHandleRemap mapping) noexcept
{
    CThrownPetal::RemapTransferredReferences(mapping);
    damage_owner_ref=RemapTransferredHandle(damage_owner_ref,mapping);
    lease_owner_ref=RemapTransferredHandle(lease_owner_ref,mapping);
    for(auto& d:debts) d.attacker=RemapTransferredHandle(d.attacker,mapping);
    for(auto& s:summons) s.entity=RemapTransferredHandle(s.entity,mapping);
    for(auto& hit:hit_cooldowns) hit.entity=RemapTransferredHandle(hit.entity,mapping);
    for(auto& ref:granted_petals) ref=RemapTransferredHandle(ref,mapping);
    // 放置点属于原世界，转图后不再执行回程。
    placed_world_ref={}; phase=0;
}
SExpansionPetalVisual CExpansionPetal::GetRuntimeVisual() const
{
    SExpansionPetalVisual visual;
    visual.roll_a=static_cast<std::uint8_t>(std::clamp(roll_a,0,6));
    visual.roll_b=static_cast<std::uint8_t>(std::clamp(roll_b,0,6));
    visual.radius=Radius();
    const auto type=GetPetalType();
    if(type==P::Dice || type==P::Card) visual.variant=visual.roll_a;
    if(type==P::Domino)
        visual.variant=static_cast<std::uint8_t>(expansion_logic::DominoVariant(std::clamp(roll_a,1,6),std::clamp(roll_b,1,6)));
    if(type==P::Dice || type==P::Card || type==P::Domino || type==P::Bean || type==P::Coral)
        visual.damage_multiplier=runtime_damage_multiplier;
    if(type==P::Clay)
        visual.damage_multiplier=expansion_logic::ClayMultiplier(distance,WorldTileSize(GameWorld()),expansion_petal_config::clay_full_distance_tiles);
    visual.damage=m_final_petal_stats.damage*visual.damage_multiplier;
    if(type==P::Sponge)
    {
        visual.damage=0.f;
        const auto* flower=dynamic_cast<const CFlower*>(GetOwner());
        for(const auto& debt:debts)
            visual.damage+=debt.amount*(flower && debt.max_health_reference>0.f ?
                std::max(0.f,flower->GetFinalStats()->max_health)/debt.max_health_reference : 1.f);
    }
    if(type==P::Root) visual.counter=static_cast<std::uint32_t>(std::clamp(charges,0,10));
    if(type==P::Totem) visual.counter=static_cast<std::uint32_t>(healing_stacks.size());
    if(type==P::ElectricWeb && phase==2) visual.radius=WebRadius(GetRarity());
    if(type==P::Monstera) visual.radius=WorldTileSize(GameWorld())*expansion_petal_config::monstera_radius_tiles;
    if(type==P::Laser) visual.length=LaserLength(GameWorld());
    return visual;
}
float GetExpansionArmorReduction(const CMobBase& target)
{
    float value=0.f;
    for(const auto& state:target.GetStates())
        if(const auto* bur=dynamic_cast<const CBurArmorState*>(state.get()); bur && bur->m_timer>0.f) value=std::max(value,bur->reduction);
    return value;
}
CEntity* GetExpansionPetalDamageOwner(CPetal* petal)
{
    if(!petal) return nullptr;
    if(auto* expansion=dynamic_cast<CExpansionPetal*>(petal); expansion && expansion->damage_owner_ref.IsValid())
        return petal->GameWorld()->ResolveEntity(expansion->damage_owner_ref);
    return petal->GetOwner();
}
void AmplifyExpansionFlowerKnockback(CFlower& flower,florrbt::Vector2f velocity_before_contact)
{
    if(flower.IsDead() || flower.IsMarkedForDes() || flower.ArePetalsSuppressed() || flower.HasState<CUndeadState>()) return;
    float bonus=0.f;
    for(const auto& slot:flower.GetSlots())
    {
        if(!slot.m_available || slot.IsBanned()) continue;
        for(const auto* petal:slot.m_p_petals)
            if(petal && petal->GetPetalType()==P::Rubber && !petal->IsDead() && !petal->IsMarkedForDes()) bonus+=.3f*GetLevel(petal->GetRarity());
    }
    flower.m_vel+=(flower.m_vel-velocity_before_contact)*bonus;
}
bool CanFlowerAffectGhost(const CFlower& flower, ERarity rarity)
{
    for(const auto& slot:flower.GetSlots())
        if(slot.m_available && !slot.IsBanned() && slot.m_p_proto && slot.m_p_proto->m_type==P::ParanormalGoggles &&
            GetLevel(slot.m_stored_rarity)>=GetLevel(rarity) && slot.GetBonusCopyCount(&flower)>0) return true;
    return false;
}
void RegisterExpansionPetals()
{
    const std::pair<const char*,float*> settings[] = {
        {"expansion_chip_luck_bonus_per_point",&expansion_petal_config::poker_chip_luck_bonus_per_point},
        {"expansion_clay_full_distance_tiles",&expansion_petal_config::clay_full_distance_tiles},
        {"expansion_laser_length_tiles",&expansion_petal_config::laser_length_tiles},
        {"expansion_laser_body_damage",&expansion_petal_config::laser_body_damage},
        {"expansion_monstera_radius_tiles",&expansion_petal_config::monstera_radius_tiles},
        {"expansion_monstera_lifetime",&expansion_petal_config::monstera_lifetime},
        {"expansion_powder_threat_radius_tiles",&expansion_petal_config::powder_threat_radius_tiles},
        {"expansion_mecha_antennae_fov_factor",&expansion_petal_config::mecha_antennae_fov_factor},
        {"expansion_electric_web_slow_relief",&expansion_petal_config::electric_web_slow_relief},
        {"expansion_mecha_missile_turn_speed",&expansion_petal_config::mecha_missile_turn_speed},
        {"expansion_mecha_missile_target_tiles",&expansion_petal_config::mecha_missile_target_tiles},
        {"expansion_jelly_contact_cooldown",&expansion_petal_config::jelly_contact_cooldown},
    };
    for(const auto& [name,value]:settings)
        game_config::GetConfigEntries().try_emplace(name,config_entry{
            [value](const std::string& text){
                float candidate=*value;
                game_config::SetConfigValue(candidate,text);
                if(candidate>=0.f && candidate!=*value) { *value=candidate; game_config::AdvanceConfigRevision(); }
            },
            [value]{return game_config::GetConfigValue(*value);}
        });
    for(int id=static_cast<int>(P::Square);id<=static_cast<int>(P::ChampionCrown);++id)
    {
        CPetalPrototype proto;
        proto.m_p_behavior=std::make_unique<CExpansionBehavior>(static_cast<P>(id));
        RegisterPetalPrototype<CExpansionPetal>(static_cast<P>(id),std::move(proto));
    }
}

namespace
{
void WriteHandle(const CSnapshotWriter& writer, const char* name, const SEntityHandle& handle)
{
    auto value=MakeJsonObject(); CSnapshotWriter node(value.get());
    node.Field("id",handle.id); node.UInt64("generation",handle.generation);
    node.Field("world",handle.world_id); node.UInt64("instance",handle.world_instance_generation);
    writer.Node(name,value.release());
}
SEntityHandle ReadHandle(const CSnapshotReader& reader,const char* name)
{
    CSnapshotReader node(reader.Node(name));
    return {node.Int("id",-1),node.UInt64("generation"),node.UInt32("world"),node.UInt64("instance")};
}
void WriteSpongeDebts(const CSnapshotWriter& writer,const std::vector<SPetalDamageDebt>& debts)
{
    auto values=MakeJsonArray();
    for(const auto& debt:debts)
    {
        auto value=MakeJsonObject(); CSnapshotWriter node(value.get());
        node.Field("amount",debt.amount); node.Field("seconds",debt.seconds);
        node.Field("type",static_cast<int>(debt.type)); node.Field("nonlethal",debt.nonlethal);
        node.Field("max_health_reference",debt.max_health_reference);
        WriteHandle(node,"attacker",debt.attacker); AppendJson(values.get(),value.release());
    }
    writer.Node("debts",values.release());
}
bool ReadSpongeDebts(const CSnapshotReader& reader,std::vector<SPetalDamageDebt>& debts,std::string& error)
{
    std::vector<SPetalDamageDebt> restored;
    const auto* values=reader.Node("debts");
    if(reader.Has("debts") && (!json_is_array(values) || json_array_size(values)>262144))
    { error="Invalid sponge debt array"; return false; }
    for(size_t i=0;i<json_array_size(values);++i)
    {
        CSnapshotReader node(json_array_get(values,i));
        if(!node.IsValid() || !json_is_number(node.Node("amount")) || !json_is_number(node.Node("seconds")) ||
            !json_is_integer(node.Node("type")))
        { error="Invalid sponge debt record"; return false; }
        SPetalDamageDebt debt{node.Float("amount"),node.Float("seconds"),static_cast<EDamageType>(node.Int("type")),
            ReadHandle(node,"attacker"),node.Bool("nonlethal"),node.Float("max_health_reference")};
        if(!std::isfinite(debt.amount) || debt.amount<0.f || !std::isfinite(debt.seconds) || debt.seconds<0.f ||
            !std::isfinite(debt.max_health_reference) || debt.max_health_reference<0.f || node.Int("type")<0 || node.Int("type")>7)
        { error="Invalid sponge debt"; return false; }
        restored.push_back(debt);
    }
    debts=std::move(restored);
    return true;
}
}
void CSpongeDebtState::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("version",1);
    WriteSpongeDebts(writer,m_debts);
}
bool CSpongeDebtState::RestoreSnapshot(const CSnapshotReader& reader,std::string& error)
{
    if(!reader.IsValid() || reader.Int("version",1)!=1 || !reader.Has("debts"))
    { error="Invalid sponge debt state snapshot"; return false; }
    if(!ReadSpongeDebts(reader,m_debts,error)) return false;
    m_timer=m_debts.empty()?0.f:endless;
    return true;
}
void CExpansionPetal::CaptureExpansionRuntime(CSnapshotWriter& w) const
{
    w.Field("version",2);
    w.Field("phase",phase); w.Field("charges",charges); w.Field("generation",generation);
    w.Field("roll_a",roll_a); w.Field("roll_b",roll_b);
    w.Field("action_timer",action_timer); w.Field("pulse_timer",pulse_timer); w.Field("poison_budget",poison_budget);
    w.Field("distance",distance); w.Field("damage_multiplier",runtime_damage_multiplier); w.Field("health_multiplier",runtime_health_multiplier);
    w.Field("input_latched",input_latched); w.Field("completed",completed); w.Field("initialized",initialized);
    w.Field("previous_flower_pos",previous_flower_pos); w.Field("placed_pos",placed_pos);
    WriteHandle(w,"placed_world",placed_world_ref); WriteHandle(w,"damage_owner",damage_owner_ref); WriteHandle(w,"lease_owner",lease_owner_ref);
    w.UInt64("random_state",random_state);
    w.UInt64("slot_epoch",slot_epoch);
    WriteSpongeDebts(w,debts);
    auto summon_values=MakeJsonArray();
    for(const auto& s:summons)
    {
        auto value=MakeJsonObject(); CSnapshotWriter node(value.get());
        WriteHandle(node,"entity",s.entity); node.Field("seconds",s.seconds); AppendJson(summon_values.get(),value.release());
    }
    w.Node("summons",summon_values.release());
    auto hits=MakeJsonArray();
    for(const auto& hit:hit_cooldowns)
    {
        auto value=MakeJsonObject(); CSnapshotWriter node(value.get());
        WriteHandle(node,"entity",hit.entity); node.Field("seconds",hit.seconds); AppendJson(hits.get(),value.release());
    }
    w.Node("hit_cooldowns",hits.release());
    auto stacks=MakeJsonArray();
    for(float seconds:healing_stacks) AppendJson(stacks.get(),json_real(seconds));
    w.Node("healing_stacks",stacks.release());
    auto grants=MakeJsonArray();
    for(const auto& ref:granted_petals)
    {
        auto value=MakeJsonObject(); CSnapshotWriter node(value.get()); WriteHandle(node,"entity",ref);
        AppendJson(grants.get(),value.release());
    }
    w.Node("granted_petals",grants.release());
}
bool CExpansionPetal::RestoreExpansionRuntime(const CSnapshotReader& r,std::string& error)
{
    if(!r.IsValid()) return true;
    const int version=r.Int("version",1);
    if(version!=1 && version!=2) { error="Unsupported expansion petal runtime version"; return false; }
    for(const char* key:{"version","phase","charges","generation","roll_a","roll_b"})
        if(r.Has(key) && !json_is_integer(r.Node(key))) { error="Invalid expansion petal integer"; return false; }
    for(const char* key:{"action_timer","pulse_timer","poison_budget","distance","damage_multiplier","health_multiplier"})
        if(r.Has(key) && !json_is_number(r.Node(key))) { error="Invalid expansion petal number"; return false; }
    phase=r.Int("phase"); charges=r.Int("charges"); generation=r.Int("generation");
    roll_a=r.Int("roll_a"); roll_b=r.Int("roll_b");
    action_timer=r.Float("action_timer"); pulse_timer=r.Float("pulse_timer"); poison_budget=r.Float("poison_budget");
    distance=r.Float("distance"); runtime_damage_multiplier=r.Float("damage_multiplier",1.f); runtime_health_multiplier=r.Float("health_multiplier",1.f);
    input_latched=r.Bool("input_latched"); completed=r.Bool("completed"); initialized=r.Bool("initialized");
    previous_flower_pos=r.Vector2("previous_flower_pos"); placed_pos=r.Vector2("placed_pos");
    placed_world_ref=ReadHandle(r,"placed_world"); damage_owner_ref=ReadHandle(r,"damage_owner"); lease_owner_ref=ReadHandle(r,"lease_owner");
    random_state=r.UInt64("random_state");
    slot_epoch=r.UInt64("slot_epoch");
    for(float value:{action_timer,pulse_timer,poison_budget,distance,runtime_damage_multiplier,runtime_health_multiplier})
        if(!std::isfinite(value) || value<0.f) { error="Invalid expansion petal scalar"; return false; }
    if(phase<0 || phase>3 || charges<0 || charges>10 || generation<0 || generation>2 || roll_a<0 || roll_a>6 || roll_b<0 || roll_b>6)
    { error="Invalid expansion petal state"; return false; }
    if(!std::isfinite(previous_flower_pos.x) || !std::isfinite(previous_flower_pos.y) || !std::isfinite(placed_pos.x) || !std::isfinite(placed_pos.y))
    { error="Invalid expansion petal position"; return false; }
    if(version==2 && GetPetalType()==P::Dice && (roll_a<1 || action_timer>=1.f ||
        (runtime_damage_multiplier!=1.f && runtime_damage_multiplier!=35.f) ||
        (runtime_damage_multiplier==35.f && roll_a!=6)))
    { error="Invalid dice result"; return false; }
    if(version==2 && GetPetalType()==P::Domino && (roll_a<1 || roll_b<1 ||
        runtime_damage_multiplier!=float(roll_a*roll_b) || runtime_health_multiplier!=1.f))
    { error="Invalid domino result"; return false; }
    debts.clear(); summons.clear(); healing_stacks.clear(); granted_petals.clear(); hit_cooldowns.clear();
    for(const char* key:{"debts","summons","healing_stacks","granted_petals","hit_cooldowns"})
        if(r.Has(key) && (!json_is_array(r.Node(key)) || json_array_size(r.Node(key))>262144))
        { error="Invalid expansion petal runtime array"; return false; }
    if(!ReadSpongeDebts(r,debts,error)) return false;
    const auto* values=r.Node("summons");
    for(size_t i=0;i<json_array_size(values);++i)
    {
        CSnapshotReader node(json_array_get(values,i));
        if(!node.IsValid() || !json_is_number(node.Node("seconds"))) { error="Invalid summon record"; return false; }
        const float seconds=node.Float("seconds");
        if(!std::isfinite(seconds) || seconds < -1.f) { error="Invalid summon lifetime"; return false; }
        summons.push_back({ReadHandle(node,"entity"),seconds});
    }
    values=r.Node("healing_stacks");
    for(size_t i=0;i<json_array_size(values);++i)
    {
        if(!json_is_number(json_array_get(values,i))) { error="Invalid totem record"; return false; }
        const float seconds=static_cast<float>(json_number_value(json_array_get(values,i)));
        if(!std::isfinite(seconds) || seconds<0.f || seconds>10.f) { error="Invalid totem lifetime"; return false; }
        healing_stacks.push_back(seconds);
    }
    values=r.Node("hit_cooldowns");
    for(size_t i=0;i<json_array_size(values);++i)
    {
        CSnapshotReader node(json_array_get(values,i));
        if(!node.IsValid() || !json_is_number(node.Node("seconds"))) { error="Invalid contact record"; return false; }
        const float seconds=node.Float("seconds");
        if(!std::isfinite(seconds) || seconds<0.f) { error="Invalid petal contact cooldown"; return false; }
        hit_cooldowns.push_back({ReadHandle(node,"entity"),seconds});
    }
    values=r.Node("granted_petals");
    for(size_t i=0;i<json_array_size(values);++i) granted_petals.push_back(ReadHandle(CSnapshotReader(json_array_get(values,i)),"entity"));
    // 旧快照中 Domino 允许零点、Dice 未存储定时结果；只在迁移时转换一次。
    if(version==1 && GetPetalType()==P::Domino)
    {
        roll_a=std::max(1,roll_a); roll_b=std::max(1,roll_b);
        runtime_damage_multiplier=float(roll_a*roll_b); runtime_health_multiplier=1.f;
    }
    if(version==1 && GetPetalType()==P::Dice)
    {
        action_timer=std::fmod(action_timer,1.f);
        RollDice(*this,Luck(dynamic_cast<const CFlower*>(GetOwner())));
    }
    return true;
}
