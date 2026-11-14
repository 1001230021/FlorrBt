#pragma once
#include <array>
#include <span>
// 由 tools/extract_wasp_missiles.mjs 从原 SVG 生成；偏移和半径以宿主半径为单位。
struct SWaspMissileMount { float forward, side, radius, angle; };
enum class EWaspMissileModel { Normal, Mecha, Hel, Scorpion };
inline constexpr std::array wasp_missile_mounts{
    SWaspMissileMount{-1.104729532f, -0.000000266f, 0.492441140f, -3.141577819f}
};
inline constexpr std::array scorpion_missile_mounts{
    SWaspMissileMount{-0.647971618f, 0.000000000f, 0.171611083f, 0.000000000f}
};
inline constexpr std::array mecha_wasp_missile_mounts{
    SWaspMissileMount{-0.953847154f, -0.000009320f, 0.599124691f, -3.141577819f}
};
inline constexpr std::array hel_wasp_missile_mounts{
    SWaspMissileMount{0.798343339f, -0.441821026f, 0.139665910f, 0.300015576f},
    SWaspMissileMount{0.628026627f, -0.256695351f, 0.132356708f, -0.099916659f},
    SWaspMissileMount{0.572126627f, 0.062481578f, 0.136561711f, 0.200037204f},
    SWaspMissileMount{0.686662520f, 0.326195091f, 0.141632601f, -0.400017105f},
    SWaspMissileMount{0.797124492f, 0.510336448f, 0.132360707f, 0.099974718f}
};
inline std::span<const SWaspMissileMount> WaspMissileMounts(EWaspMissileModel model)
{
    switch (model)
    {
    case EWaspMissileModel::Scorpion: return scorpion_missile_mounts;
    case EWaspMissileModel::Normal: return wasp_missile_mounts;
    case EWaspMissileModel::Hel: return hel_wasp_missile_mounts;
    default: return mecha_wasp_missile_mounts;
    }
}
