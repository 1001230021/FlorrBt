#include "test_framework.h"
#include "Engine/json_value.h"
#include "Shared/drop_rate.h"
#include <cmath>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <tuple>

namespace
{
using M = EMobType;
using P = EPetalType;
using R = ERarity;

struct WikiRoundedGroup
{
    M mob;
    R mob_rarity;
    P petal;
    double published_total;
};

// The 22 overfull groups in the 2026-11-10 cache. No general rounding allowance:
// every other mob/rarity/petal group must sum to at most one.
constexpr WikiRoundedGroup kWikiRoundedGroups[] = {
    { M::DesertCentipede, R::Legendary, P::Salt, 1.001 },
    { M::Digger, R::Legendary, P::Cutter, 1.001 },
    { M::HelBeetle, R::Legendary, P::DarkMark, 1.001 },
    { M::HelBeetle, R::Mythic, P::DarkMark, 1.0003 },
    { M::HelBeetle, R::Ultra, P::DarkMark, 1.0002 },
    { M::HelCentipede, R::Legendary, P::Domino, 1.001 },
    { M::HelCentipede, R::Mythic, P::DarkMark, 1.00005 },
    { M::HelCentipede, R::Mythic, P::Domino, 1.0003 },
    { M::HelCentipede, R::Ultra, P::Domino, 1.0002 },
    { M::HelSpider, R::Legendary, P::DarkMark, 1.001 },
    { M::HelSpider, R::Mythic, P::DarkMark, 1.0003 },
    { M::HelSpider, R::Ultra, P::DarkMark, 1.0002 },
    { M::HelWasp, R::Legendary, P::DarkMark, 1.001 },
    { M::HelWasp, R::Mythic, P::DarkMark, 1.0003 },
    { M::HelWasp, R::Ultra, P::DarkMark, 1.0002 },
    { M::MechaWasp, R::Mythic, P::MechaAntennae, 1.001 },
    { M::NazarBeetle, R::Ultra, P::NazarAmulet, 1.0002 },
    { M::Sandstorm, R::Legendary, P::Sand, 1.001 },
    { M::Shell, R::Legendary, P::Shell, 1.001 },
    { M::Shell, R::Mythic, ToPetalType(EModPetalType::Magnet), 1.0003 },
    { M::Shell, R::Ultra, ToPetalType(EModPetalType::Magnet), 1.0002 },
    { M::TermiteMound, R::Legendary, P::Relic, 1.001 },
};

double ExpansionRate(M mob, R mob_rarity, P petal, R petal_rarity)
{
    double result = 0;
    for (const auto& drop : QueryDropRates(mob, mob_rarity))
        if (drop.type == petal && drop.rarity == petal_rarity) result += drop.drop_rate;
    return result;
}

bool IsExpansionMob(M mob)
{
    if (mob == M::SummonedMummy || mob == M::SummonedSandstorm) return false;
    const auto id = static_cast<size_t>(mob);
    return id >= 45 && id < mob_type_names.size() && mob_type_names[id] != "None";
}

bool IsExpansionPetal(P petal)
{
    return static_cast<int>(petal) >= 81 && static_cast<int>(petal) <= 128;
}

std::filesystem::path ExpansionDataRoot()
{
    // Works in a normal test build, from the repository root, and in a standalone build.
    for (auto start : { std::filesystem::current_path(), std::filesystem::absolute(__FILE__).parent_path() })
    {
        for (auto dir = start; !dir.empty(); dir = dir.parent_path())
        {
            if (std::filesystem::exists(dir / "data/spawn_rules/expansion.spawn.json")) return dir;
            if (dir == dir.parent_path()) break;
        }
    }
    return {};
}

std::optional<CJsonValue> ExpansionJson(const char* relative)
{
    const auto root = ExpansionDataRoot();
    CHECK(!root.empty());
    if (root.empty()) return std::nullopt;
    std::string error;
    auto value = CJsonValue::LoadFromFile(root / relative, &error);
    CHECK(value.has_value());
    CHECK(error.empty());
    return value;
}

M ExpansionMobByName(const std::string& name)
{
    for (size_t i = 1; i < mob_type_names.size(); ++i)
    {
        const M mob = static_cast<M>(i);
        if (IsKnownMobTypeId(static_cast<int>(i)) && MatchMobTypeAlias(name, mob)) return mob;
    }
    return M::None;
}

bool SameJson(const CJsonValue& a, const CJsonValue& b)
{
    if (a.IsNull()) return b.IsNull();
    if (a.IsBool()) return b.IsBool() && a.AsBool() == b.AsBool();
    if (a.IsNumber()) return b.IsNumber() && a.AsNumber() == b.AsNumber();
    if (a.IsString()) return b.IsString() && a.AsString() == b.AsString();
    if (a.IsArray())
    {
        if (!b.IsArray() || a.AsArray().size() != b.AsArray().size()) return false;
        for (size_t i = 0; i < a.AsArray().size(); ++i)
            if (!SameJson(a.AsArray()[i], b.AsArray()[i])) return false;
        return true;
    }
    if (!b.IsObject() || a.AsObject().size() != b.AsObject().size()) return false;
    for (const auto& [key, value] : a.AsObject())
        if (!b.Find(key) || !SameJson(value, *b.Find(key))) return false;
    return true;
}

auto ExpansionSnapshot()
{
    std::vector<std::tuple<int, int, int, int, double>> snapshot;
    for (const auto& [key, drops] : GetDropRateTable())
        for (const auto& drop : drops)
            snapshot.emplace_back(static_cast<int>(key.mob_type), static_cast<int>(key.rarity),
                                  static_cast<int>(drop.type), static_cast<int>(drop.rarity), drop.drop_rate);
    std::sort(snapshot.begin(), snapshot.end());
    return snapshot;
}
} // namespace

TEST(ExpansionDropsRetainLegacyRewardsAndIds)
{
    RegisterDropRates();
    CHECK(static_cast<int>(M::FireflyLarva) == 44);
    CHECK(static_cast<int>(P::Square) == 81);
    CHECK(static_cast<int>(P::ChampionCrown) == 128);
    CHECK_NEAR(ExpansionRate(M::Rock, R::Common, P::Rock, R::Common), .455, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Bee, R::Common, P::Stinger, R::Unusual), .164, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Beetle, R::Common, P::BeetleEgg, R::Common), .667, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Rock, R::Super, P::Moon, R::Ultra), .005, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Rock, R::Eternal, P::Moon, R::Super), .05 + .05 * .005 * .005 * .005, 1e-12);
    for (const auto& row : expansion_drop_rates::kWikiRows)
        CHECK(IsExpansionMob(row.mob) || IsExpansionPetal(row.petal));
}

TEST(ExpansionDropsUseCachedWikiPercentagesAndMinimumTiers)
{
    RegisterDropRates();
    CHECK_NEAR(ExpansionRate(M::EvilCentipede, R::Common, P::Grapes, R::Common), .191, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Shell, R::Common, P::Pearl, R::Unusual), .164, 1e-12);
    // Lotus's petal page is blank: the Roach loot cards supply these actual values.
    CHECK_NEAR(ExpansionRate(M::Roach, R::Common, P::Lotus, R::Common), .191, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Roach, R::Super, P::Lotus, R::Ultra), .187, 1e-12);
    CHECK_NEAR(ExpansionRate(M::MechaWasp, R::Mythic, P::MechaMissile, R::Mythic), .023, 1e-12);
    CHECK_NEAR(ExpansionRate(M::MechaWasp, R::Super, P::MechaMissile, R::Ultra), .955, 1e-12);
    CHECK(ExpansionRate(M::MechaWasp, R::Legendary, P::MechaMissile, R::Legendary) == 0);
    CHECK_NEAR(ExpansionRate(M::DiverAnt, R::Super, P::DeadLeaf, R::Ultra), .984, 1e-12);
    CHECK_NEAR(ExpansionRate(M::NazarBeetle, R::Ultra, P::NazarAmulet, R::Ultra), .0002, 1e-12);
    CHECK_NEAR(ExpansionRate(M::NazarBeetle, R::Ultra, P::NazarAmulet, R::Epic), 1.0, 1e-12);
}

TEST(ExpansionDropsKeepSpecialCrownAndSquareRarities)
{
    RegisterDropRates();
    for (R rarity : { R::Common, R::Unusual, R::Rare, R::Epic, R::Legendary,
                      R::Mythic, R::Ultra, R::Super, R::Eternal, R::Unique })
    {
        const auto& square = QueryDropRates(M::Square, rarity);
        CHECK(square.size() == 1);
        if (!square.empty())
        {
            CHECK(square.front().type == P::Square && square.front().rarity == R::Common);
            CHECK_NEAR(square.front().drop_rate, 1.0, 1e-12);
        }
    }
    CHECK_NEAR(ExpansionRate(M::PharaohBeetle, R::Super, P::PharaohCrown, R::Unique), .004, 1e-12);
    CHECK_NEAR(ExpansionRate(M::PharaohBeetle, R::Eternal, P::PharaohCrown, R::Unique), .004, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Ghost, R::Super, P::ChampionCrown, R::Ultra), .01, 1e-12);
    for (const auto& [key, drops] : GetDropRateTable())
        for (const auto& drop : drops)
        {
            if (drop.type == P::PharaohCrown)
                CHECK(key.mob_type == M::PharaohBeetle && drop.rarity == R::Unique);
            if (drop.type == P::ChampionCrown)
                CHECK(key.mob_type == M::Ghost && drop.rarity == R::Ultra);
            if (IsExpansionPetal(drop.type) && key.rarity == R::Super)
                CHECK(drop.rarity != R::Super);
        }
}

TEST(ExpansionDropsRegistrationIsIdempotentAndProbabilitiesAreValid)
{
    RegisterDropRates();
    const auto first = ExpansionSnapshot();
    RegisterDropRates();
    CHECK(first == ExpansionSnapshot());
    size_t rounded_groups = 0;
    for (const auto& [key, drops] : GetDropRateTable())
    {
        std::set<std::pair<P, R>> seen;
        std::map<P, double> totals;
        for (const auto& drop : drops)
        {
            if (!IsExpansionMob(key.mob_type) && !IsExpansionPetal(drop.type)) continue;
            CHECK(IsKnownMobTypeId(static_cast<int>(key.mob_type)));
            CHECK(IsKnownPetalTypeId(static_cast<int>(drop.type)));
            CHECK(IsKnownRarity(key.rarity) && IsKnownRarity(drop.rarity));
            CHECK(std::isfinite(drop.drop_rate) && drop.drop_rate > 0 && drop.drop_rate <= 1);
            CHECK(seen.insert(std::make_pair(drop.type, drop.rarity)).second);
            totals[drop.type] += drop.drop_rate;
        }
        for (const auto& [petal, total] : totals)
        {
            const WikiRoundedGroup* allowed = nullptr;
            for (const auto& group : kWikiRoundedGroups)
                if (group.mob == key.mob_type && group.mob_rarity == key.rarity && group.petal == petal)
                    allowed = &group;
            if (allowed)
            {
                ++rounded_groups;
                CHECK_NEAR(total, allowed->published_total, 1e-12);
            }
            else CHECK(total <= 1.0 + 1e-12);
        }
    }
    CHECK(rounded_groups == std::size(kWikiRoundedGroups));
}

TEST(ExpansionDropsRoundedWikiGroupsSaturateWithoutDuplicatePetals)
{
    RegisterDropRates();
    const auto saved_rng = GetRng();
    GetRng().seed(20261110);
    for (const auto& group : kWikiRoundedGroups)
    {
        // Inspect real production draws, not a separate reimplementation of RollDrops.
        for (int trial = 0; trial < 256; ++trial)
        {
            const auto drops = RollDrops(group.mob, group.mob_rarity);
            std::set<P> seen;
            size_t count = 0;
            for (const auto& drop : drops)
            {
                CHECK(seen.insert(drop.type).second);
                if (drop.type == group.petal) ++count;
            }
            CHECK(count == 1); // total >= 1 saturates; no miss and no second copy
        }
    }
    GetRng() = saved_rng;
}

TEST(ExpansionDropsUseLocalIdsAndNamedRaritiesInsteadOfWikiNumbers)
{
    RegisterDropRates();
    // Cache: Square petal ID 4, Square mob ID 18, Pharaoh mob ID 78,
    // MechaWasp mob ID 71. These are deliberately different from FBT's IDs.
    CHECK(static_cast<int>(P::Square) == 81);
    CHECK(static_cast<int>(M::Square) == 49);
    CHECK(static_cast<int>(M::PharaohBeetle) == 83);
    CHECK(static_cast<int>(M::MechaWasp) == 78);
    CHECK(static_cast<int>(P::PharaohCrown) == 121);
    CHECK(static_cast<int>(R::Eternal) == 9 && static_cast<int>(R::Unique) == 10);
    CHECK_NEAR(ExpansionRate(M::PharaohBeetle, R::Super, P::PharaohCrown, R::Unique), .004, 1e-12);
    CHECK(ExpansionRate(M::PharaohBeetle, R::Super, P::PharaohCrown, R::Eternal) == 0);
    CHECK(ExpansionRate(M::Moth, R::Super, P::MechaMissile, R::Ultra) == 0);
}

TEST(ExpansionDropsHaveExactWikiRowsAfterLegacyInitialization)
{
    RegisterDropRates();
    for (const auto& row : expansion_drop_rates::kWikiRows)
    {
        if (expansion_drop_rates::IsConditionalMagicVariant(row.petal))
        {
            // The exact Wiki row describes replacement of the base roll, never a second roll.
            CHECK(ExpansionRate(row.mob, row.mob_rarity, row.petal, row.petal_rarity) == 0);
            const P base = row.petal == P::MagicCotton ? P::Cotton :
                row.petal == P::MagicStick ? P::MysteriousStick :
                row.mob == M::EvilCentipede ? P::Grapes : P::Peas;
            CHECK_NEAR(ExpansionRate(row.mob, row.mob_rarity, base, row.petal_rarity), row.probability, 1e-12);
        }
        else CHECK_NEAR(ExpansionRate(row.mob, row.mob_rarity, row.petal, row.petal_rarity), row.probability, 1e-12);
    }
    CHECK_NEAR(ExpansionRate(M::Bush, R::Common, P::Cotton, R::Common), .662, 1e-12);
    CHECK_NEAR(ExpansionRate(M::Centipede, R::Common, P::Peas, R::Common), .191, 1e-12);
    for (const auto& [key, drops] : GetDropRateTable())
        for (const auto& drop : drops) CHECK(!expansion_drop_rates::IsConditionalMagicVariant(drop.type));
    // No accidental legacy-style extrapolation of special Nazar Amulet tiers.
    CHECK(ExpansionRate(M::NazarBeetle, R::Eternal, P::NazarAmulet, R::Super) == 0);
    CHECK_NEAR(ExpansionRate(M::NazarBeetle, R::Eternal, P::NazarAmulet, R::Epic), .96, 1e-12);
}

TEST(ExpansionDropsEternalProgressionKeepsRareRewardsOutOfTheOrdinaryCurve)
{
    RegisterDropRates();
    // MechaMissile has a 95.5% Super->Ultra source; Eternal uses the existing FBT curve.
    const double super_rate = .05 + .05 * .955 * .955 * .955;
    const double ultra_rate = .70 + .20 * .955;
    CHECK_NEAR(ExpansionRate(M::MechaWasp, R::Eternal, P::MechaMissile, R::Super), super_rate, 1e-12);
    CHECK_NEAR(ExpansionRate(M::MechaWasp, R::Eternal, P::MechaMissile, R::Ultra), ultra_rate, 1e-12);
    CHECK_NEAR(ExpansionRate(M::MechaWasp, R::Eternal, P::MechaMissile, R::Mythic),
               1 - super_rate - ultra_rate, 1e-12);
    CHECK(ExpansionRate(M::PharaohBeetle, R::Eternal, P::PharaohCrown, R::Super) == 0);
    CHECK(ExpansionRate(M::Ghost, R::Eternal, P::ChampionCrown, R::Super) == 0);
    CHECK_NEAR(ExpansionRate(M::Ghost, R::Eternal, P::ChampionCrown, R::Ultra), .01, 1e-12);
}

TEST(ExpansionSpawnProfilesCoverAll37MobsAnd48PetalPathsWhenOptedIn)
{
    RegisterDropRates();
    const auto rules = ExpansionJson("data/spawn_rules/expansion.spawn.json");
    if (!rules) return;
    const auto* profiles = rules->Find("profiles");
    CHECK(profiles && profiles->IsObject());
    if (!profiles || !profiles->IsObject()) return;
    std::set<M> reachable;
    // Configuration coverage only: the user explicitly keeps this file disabled.
    // Use only compatible garden-profile bindings: orphan opt-in profiles don't count.
    for (const auto& [name, profile] : profiles->AsObject())
    {
        const auto* pool = profile.Find("base_pool");
        CHECK(pool && pool->IsArray() && !pool->AsArray().empty());
        if (!pool || !pool->IsArray()) continue;
        std::set<M> seen;
        for (const auto& entry : pool->AsArray())
        {
            const auto* mob = entry.Find("mob");
            const auto* weight = entry.Find("weight");
            CHECK(mob && mob->IsString() && weight && weight->IsNumber());
            if (!mob || !weight) continue;
            const M type = ExpansionMobByName(mob->AsString());
            CHECK(type != M::None);
            CHECK(std::isfinite(weight->AsNumber()) && weight->AsNumber() > 0);
            CHECK(seen.insert(type).second);
            CHECK(type != M::Gambler && type != M::Dummy && type != M::MechaFlower);
            if (name.starts_with("garden_")) reachable.insert(type);
        }
    }
    size_t new_mobs = 0;
    for (size_t id = 45; id < mob_type_names.size(); ++id)
    {
        const M mob = static_cast<M>(id);
        if (!IsExpansionMob(mob)) continue;
        ++new_mobs;
        CHECK(reachable.contains(mob));
        CHECK(!QueryDropRates(mob, R::Common).empty());
    }
    CHECK(new_mobs == 37);
    std::set<P> obtainable;
    for (const auto& [key, drops] : GetDropRateTable())
        if (reachable.contains(key.mob_type) && GetRaritySortRank(key.rarity) <= GetRaritySortRank(R::Super))
            for (const auto& drop : drops) if (IsExpansionPetal(drop.type)) obtainable.insert(drop.type);
    CHECK(obtainable.size() == 45); // three more require a qualified recipient's primary Orb
    const auto direct = obtainable;
    for (P base : direct)
    {
        const P converted = expansion_drop_rates::MagicVariantForBasePetal(base);
        if (converted != P::None) obtainable.insert(converted);
    }
    CHECK(obtainable.size() == 48); // conditional paths, not unconditional duplicate drops
    for (int id = 81; id <= 128; ++id) CHECK(obtainable.contains(static_cast<P>(id)));
}

TEST(ExpansionSpawnCompatibilityProtectsExistingBeginnerZones)
{
    const auto original = ExpansionJson("data/spawn_rules/garden.spawn.json");
    const auto expanded = ExpansionJson("data/spawn_rules/expansion.spawn.json");
    if (!original || !expanded) return;
    const auto* old_profiles = original->Find("profiles");
    const auto* new_profiles = expanded->Find("profiles");
    CHECK(old_profiles && new_profiles);
    if (!old_profiles || !new_profiles) return;
    CHECK(original->Find("modifiers") && expanded->Find("modifiers"));
    if (original->Find("modifiers") && expanded->Find("modifiers"))
        CHECK(SameJson(*original->Find("modifiers"), *expanded->Find("modifiers")));
    for (const char* name : { "garden_mixed_no_hornet", "garden_mixed", "garden_pollinator", "garden_spider_den" })
    {
        CHECK(old_profiles->Find(name) && new_profiles->Find(name));
        if (old_profiles->Find(name) && new_profiles->Find(name))
            CHECK(SameJson(*old_profiles->Find(name), *new_profiles->Find(name)));
    }
    for (const char* map : { "data/maps/garden.tmj", "data/maps/garden_walltest.tmj" })
    {
        const auto value = ExpansionJson(map);
        if (!value || !value->Find("layers")) continue;
        size_t zones = 0;
        for (const auto& layer : value->Find("layers")->AsArray())
        {
            const auto* objects = layer.Find("objects");
            if (!objects) continue;
            for (const auto& object : objects->AsArray())
            {
                const auto* properties = object.Find("properties");
                if (!properties) continue;
                std::string profile;
                double difficulty = -1;
                for (const auto& property : properties->AsArray())
                {
                    const auto* name = property.Find("name");
                    const auto* field = property.Find("value");
                    if (!name || !field) continue;
                    if (name->AsString() == "spawn_profile") profile = field->AsString();
                    if (name->AsString() == "difficulty") difficulty = field->AsNumber(-1);
                }
                if (profile.empty()) continue;
                ++zones;
                const auto* old_pool = old_profiles->Find(profile);
                const auto* new_pool = new_profiles->Find(profile);
                CHECK(old_pool && new_pool);
                if (old_pool && new_pool && !SameJson(*old_pool, *new_pool)) CHECK(difficulty >= 35);
                if (profile == "garden_hornet_flight") CHECK(difficulty >= 58);
                if (profile == "garden_rock_dandelion") CHECK(difficulty >= 65);
            }
        }
        CHECK(zones > 0);
    }
}

TEST(ExpansionDropsDoNotIntroduceDeferredContentOrNpcSources)
{
    RegisterDropRates();
    for (const auto& row : expansion_drop_rates::kWikiRows)
    {
        CHECK(row.mob != M::Gambler && row.mob != M::Dummy && row.mob != M::MechaFlower);
        CHECK(row.mob != M::PlayerFlower && row.mob != M::NormalFlower);
        CHECK(GetMobTypeName(row.mob) != "None");
        CHECK(GetPetalTypeName(row.petal) != "None");
        CHECK(GetMobTypeName(row.mob).find("Worm") == std::string_view::npos);
        CHECK(GetMobTypeName(row.mob).find("Uranium") == std::string_view::npos);
        CHECK(GetPetalTypeName(row.petal) != "SoulSplitter");
        CHECK(GetPetalTypeName(row.petal) != "Uranium");
    }
    for (const auto& drop : QueryDropRates(M::Gambler, R::Super)) CHECK(!IsExpansionPetal(drop.type));
}

// Optional separate executable; otherwise integrates with the existing test registry.
#ifdef FLORRBT_EXPANSION_DROPS_STANDALONE
int main() { return test::RunAll("Expansion"); }
#endif
