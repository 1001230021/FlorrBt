#pragma once
#include "rarity.h"

// 技能资格与属性倍率分开；Exotic保留自身数值，但可以使用各档位技能。
inline bool SupportsMobSkillAtLeast(ERarity rarity, ERarity minimum)
{
    return IsKnownRarity(rarity) && IsKnownRarity(minimum) &&
           (rarity == ERarity::Exotic || GetRaritySortRank(rarity) >= GetRaritySortRank(minimum));
}

inline ERarity SkillProfileRarity(ERarity rarity)
{
    return rarity == ERarity::Exotic ? ERarity::Primordial : rarity;
}

// 邪眼甲虫的减伤不是通用技能继承项；Exotic明确不启用。
inline float NazarBeetleGuardSeconds(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Super: return 0.5f;
    case ERarity::Eternal:
    case ERarity::Unique: return 1.f;
    case ERarity::Primordial: return 3.f;
    default: return 0.f;
    }
}
