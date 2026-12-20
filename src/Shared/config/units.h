#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace game_config
{
inline constexpr float world_unit_scale = 2.0f;
inline constexpr float WorldUnits(float value) { return value * world_unit_scale; }

}
