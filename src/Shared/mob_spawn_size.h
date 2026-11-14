#pragma once
#include "mob_type.h"

struct SMobSpawnSize
{
    float minimum = 1.f;
    float maximum = 1.f;
    bool scales_health = false;
};

inline constexpr SMobSpawnSize MobSpawnSize(EMobType type)
{
    switch (type)
    {
    case EMobType::Cactus: return {1.f, 1.5f, true};
    case EMobType::Bush: return {1.f, 2.f, true};
    case EMobType::Sponge: return {.7f, 2.f, false};
    default: return {};
    }
}
