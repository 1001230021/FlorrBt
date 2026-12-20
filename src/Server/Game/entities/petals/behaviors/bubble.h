#pragma once

#include "summon_and_healing.h"

class CBubbleBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override
    {
        (void)rarity;
        SPetalStats stats;
        stats.health = game_config::default_bubble_base_health;
        stats.damage = 0.f;
        stats.reload = BubbleReload(rarity);
        stats.preload = game_config::default_bubble_reload_common;
        stats.copy = static_cast<int>(game_config::default_bubble_copy);
        stats.mass = game_config::default_bubble_mass;
        stats.radius = game_config::default_bubble_base_radius;
        return stats;
    }

    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt) override
    {
        if (!owner || !flower || owner->Health() <= 0.f || owner->IsMarkedForDes()) return;

        float orbit_distance = GetNeutralOrbitDistance(owner, flower);
        (void)dt;
        MovePetalToOrbit(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true);

        // 防御即可触发 Bubble，同时攻击不应屏蔽它；准备完成后在防御转为销毁的瞬间给予加速。
        if (flower->m_defending && owner->m_lifetime >= BubbleReload(rarity))
        {
            ApplyBubbleBoost(owner, flower);
            owner->Health() = 0.f;
            return;
        }
    }

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}

    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override
    {
        // 加速只发生在主动防御转销毁时，意外碰撞死亡不触发发射。
    }

  private:
    static void ApplyBubbleBoost(CPetal* owner, CFlower* flower)
    {
        if (!owner || !flower) return;

        CPetal* moon = flower->GetMoonPetal();
        florrbt::Vector2f delta = moon ? moon->Pos() - owner->Pos() : flower->Pos() - owner->Pos();
        float len = Length(delta);
        if (len <= game_config::entity_collision_epsilon)
        {
            delta = { -owner->m_vel.x, -owner->m_vel.y };
            len = Length(delta);
        }
        if (len <= game_config::entity_collision_epsilon) return;

        if (moon) moon->m_vel += delta / len * game_config::default_bubble_boost_speed *
                               std::max(0.f, game_config::default_bubble_moon_boost_multiplier);
        else flower->m_vel += delta / len * game_config::default_bubble_boost_speed;
    }
};
