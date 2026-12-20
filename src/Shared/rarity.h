#pragma once
#include <array>
#include <cstdint>
#include <string_view>

enum class ERarity : int
{
    Null = 0,
    Common,
    Unusual,
    Rare,
    Epic,
    Legendary,
    Mythic,
    Ultra,
    Super,
    Eternal,
    Unique,
    Primordial,
    Expensive = 12
};

struct SRarityColor
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t e = 0;
    uint8_t s = 0;
    uint8_t l = 0;
};

inline constexpr std::array<SRarityColor, 13> rarity_colors = {
    SRarityColor{ 0, 0, 0, 0, 0, 0 },
    SRarityColor{ 111, 211, 96, 75, 193, 164 },
    SRarityColor{ 255, 230, 93, 34, 240, 164 },
    SRarityColor{ 68, 72, 200, 159, 131, 126 },
    SRarityColor{ 134, 31, 222, 182, 181, 119 },
    SRarityColor{ 219, 31, 31, 0, 180, 118 },
    SRarityColor{ 31, 219, 222, 121, 181, 119 },
    SRarityColor{ 225, 38, 103, 226, 182, 124 },
    SRarityColor{ 40, 240, 153, 103, 209, 132 },
    SRarityColor{ 238, 238, 238, 160, 0, 224 },
    SRarityColor{ 53, 53, 53, 160, 0, 50 },
    SRarityColor{ 110, 110, 110, 0, 0, 103 },
    SRarityColor{ 180, 180, 180, 126, 126, 126 },
};

inline bool IsKnownRarity(ERarity rarity)
{
    int index = static_cast<int>(rarity);
    return index > static_cast<int>(ERarity::Null) && index < static_cast<int>(rarity_colors.size());
}

inline constexpr std::array<std::string_view, 13> rarity_names = {
    "Null",      "Common",   "Unusual", "Rare",    "Epic",      "Legendary", "Mythic",
    "Ultra",     "Super",    "Eternal", "Unique",  "Primordial", "Expensive",
};

static_assert(static_cast<int>(ERarity::Expensive) + 1 == static_cast<int>(rarity_names.size()),
              "rarity names must stay aligned with ERarity");

inline SRarityColor GetRarityColor(ERarity rarity)
{
    int index = static_cast<int>(rarity);
    if (index < 0 || index >= static_cast<int>(rarity_colors.size())) return rarity_colors[0];
    return rarity_colors[index];
}

inline std::string_view GetRarityName(ERarity rarity)
{
    int index = static_cast<int>(rarity);
    if (index < 0 || index >= static_cast<int>(rarity_names.size())) return "Null";
    return rarity_names[index];
}

inline float GetRaritySortRank(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return 1.f;
    case ERarity::Unusual:
        return 2.f;
    case ERarity::Rare:
        return 3.f;
    case ERarity::Epic:
        return 4.f;
    case ERarity::Legendary:
        return 5.f;
    case ERarity::Mythic:
        return 6.f;
    case ERarity::Ultra:
        return 7.f;
    case ERarity::Expensive:
        return 7.5f;
    case ERarity::Super:
        return 8.f;
    case ERarity::Eternal:
        return 9.f;
    case ERarity::Unique:
        return 10.f;
    case ERarity::Primordial:
        return 11.f;
    default:
        return 0.f;
    }
}
