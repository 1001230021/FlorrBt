#include "state_zone.h"
#include "../../Shared/config/mob_config.h"
#include "../../Shared/config/world_config.h"
#include "../../Shared/tools.h"
#include "entities/flower.h"
#include "entities/mob.h"
#include "entities/projectile.h"
#include "gameworld.h"
#include "states/states.h"
#include <algorithm>
#include <utility>

namespace
{
float WebReferenceMass(const CEntity* owner)
{
    if (const auto* flower = dynamic_cast<const CFlower*>(owner))
    {
        if (const SFlowerStats* stats = flower->GetFinalStats();
            stats && stats->mass > game_config::entity_collision_epsilon)
            return stats->mass;
    }
    if (owner && owner->Mass() > game_config::entity_collision_epsilon) return owner->Mass();
    return std::max(game_config::entity_collision_epsilon, game_config::mob_player_flower_mass);
}
}

CStateZone::CStateZone(CGameWorld* world, florrbt::Vector2f pos, float radius, state_factory state, zone_filter filter,
                       SEntityTypeInfo entity_type)
    : CEntity(world, pos.x, pos.y, radius, entity_type), m_state(std::move(state)), m_filter(std::move(filter))
{
}

void CStateZone::OnTickActions(float dt)
{
    if (m_timer != endless)
    {
        m_timer -= dt;
        if (m_timer <= 0.f)
        {
            MarkForDestroy(EEntityRemovalReason::Expired);
            return;
        }
    }

    m_apply_timer -= dt;
    if (m_apply_timer <= 0.f)
    {
        m_apply_timer = std::max(game_config::server_fixed_dt, m_apply_interval);
        Apply();
    }
}

void CStateZone::Apply()
{
    CGameWorld* world = GameWorld();
    if (!world || !m_state || Radius() <= 0.f) return;

    world->ForEachEntityInEdgeRange(Pos(), Radius(), [this](CEntity* entity) {
        if (!entity || entity == this || !SharesPlane(*entity)) return;
        if (entity->IsDead() || !entity->CanCollide()) return;
        const float radius = Radius() + std::max(0.f, entity->Radius());
        if (DistanceSq(Pos(), entity->Pos()) > radius * radius) return;
        if (m_filter && !m_filter(entity)) return;
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob) return;

        std::unique_ptr<CState> state = m_state(mob);
        if (state) mob->AddState(std::move(state));
    });
}

CSpiderWebZone::CSpiderWebZone(CGameWorld* world, florrbt::Vector2f pos, float radius, CEntity* owner, float lifetime,
                               float desired_speed_multiplier)
    : CStateZone(
          world, pos, radius,
          [desired_speed_multiplier,
           reference_mass = WebReferenceMass(owner)](CMobBase* mob) -> std::unique_ptr<CState> {
              auto state = std::make_unique<CWebSpeedReduceState>(mob, game_config::mob_spider_web_slow_duration,
                                                                  desired_speed_multiplier, reference_mass);
              if (!state->IsValid()) return nullptr;
              return state;
          },
          [owner_team = owner ? owner->Team() : 0,
           owner_ref = owner ? owner->GetHandle() : SEntityHandle{}](CEntity* entity) -> bool {
              if (!entity || owner_ref.RefersTo(entity->GetHandle())) return false;
              if (dynamic_cast<CProjectile*>(entity)) return false;
              if (owner_team != 0 && CheckTeam(owner_team, entity->Team())) return false;
              return true;
          },
          MakeEntityType(EEntityType::StateZone, server_spider_web_entity_type))
{
    SetTeam(owner ? owner->Team() : 0);
    if (owner) RestorePlaneState(owner->Plane(), {});
    Mass() = 0.f;
    Health() = 1.f;
    m_timer = lifetime;
    m_apply_interval = game_config::mob_spider_web_apply_interval;
}
