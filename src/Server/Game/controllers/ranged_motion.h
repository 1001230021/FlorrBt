#pragma once
#include "../entities/mob.h"
#include "../states/states.h"
#include <numbers>

inline float RangedRecoilSpeed() { return std::max(0.f,game_config::mob_hornet_recoil_speed)*.25f; }

inline float TurnRangedFacing(float current, float desired, float dt, float seconds)
{
    const float delta = std::remainder(desired-current, 2.f*std::numbers::pi_v<float>);
    const float step = std::numbers::pi_v<float>*std::max(0.f,dt)/std::max(.01f,seconds);
    return current+std::clamp(delta,-step,step);
}

// 远程单位只接近、制动或后退，不引入切向绕圈；保留状态对目标点及速度的限制。
inline void MoveRangedKeepingDistance(CMobBase& mob, const CEntity& target, float dt, float retreat_multiplier = 1.5f)
{
    if (!std::isfinite(dt) || dt<=0.f || mob.IsFacingLocked() || mob.IsMovementControlledBySkill()) return;
    const auto* stats=mob.GetFinalStats();
    if (!stats) return;
    auto away=mob.Pos()-target.Pos();
    const float distance=Length(away),gap=game_config::WorldUnits(220.f);
    const float wanted=mob.Radius()+target.Radius()+gap;
    if (distance>wanted+gap*.1f) { mob.MoveTowards(target.Pos(),dt,target.Radius()); return; }
    if (distance>=wanted-gap*.1f) { mob.MoveTowards(mob.Pos(),dt); return; }
    mob.RetreatFrom(target.Pos(),dt,retreat_multiplier);
}
