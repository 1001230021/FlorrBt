#pragma once
#include "rarity.h"

// 技能资格与数值品质分开：Expensive 实体可以解锁各档位技能，但实体自身只持有实际品质。
inline bool SupportsMobSkillAtLeast(ERarity rarity, ERarity minimum)
{
    return IsKnownRarity(rarity) && IsKnownRarity(minimum) &&
           (rarity == ERarity::Expensive || GetRaritySortRank(rarity) >= GetRaritySortRank(minimum));
}

// 邪眼甲虫的减伤不是通用技能继承项；Expensive明确不启用。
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
