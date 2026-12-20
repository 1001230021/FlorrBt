#include "mob_behavior_internal.h"

using namespace mob_behavior_detail;

bool RegisterMobs(std::string& error)
{
    CMobRegistry& registry = mob_registry_detail::MutableRegistry();
    if (registry.IsFrozen())
    {
        error.clear();
        return true;
    }

    RegisterCommonMobs();
    if (!RegisterWorldMobs(error)) return false;
    registry.MarkUnsupported(EMobType::Gambler, "Reserved type with no implementation");
    if (!RegisterEouMobs(error)) return false;
    if (!RegisterExpansionMobs(error)) return false;
    return registry.Finalize(error);
}

bool RegisterEouMobs(std::string& error)
{
    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_worker_ant_team;
        proto.m_base_stats.max_health = game_config::mob_worker_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_worker_ant_armor;
        proto.m_base_stats.damage = game_config::mob_worker_ant_damage;
        proto.m_base_stats.radius = game_config::mob_worker_ant_radius;
        proto.m_base_stats.mass = game_config::mob_worker_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouWorker, CEouWorkerAnt>(std::move(proto), EMobType::WorkerAnt))
        {
            error = "Failed to register eou worker ant prototype";
            return false;
        }
    }
    {
        // EOU 食物和尸体暂以 LeafPiece 作为视觉代理。
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_food_mob_radius;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouFood, CEouFoodMob>(std::move(proto), EMobType::LeafPiece))
        {
            error = "Failed to register eou food prototype";
            return false;
        }
    }
    {
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_cell_size;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouCell, CEouCellMob>(std::move(proto), EMobType::AntHole))
        {
            error = "Failed to register eou cell prototype";
            return false;
        }
    }
    {
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_egg_size_start;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouEgg, CEouEggMob>(std::move(proto), EMobType::AntEgg))
        {
            error = "Failed to register eou egg prototype";
            return false;
        }
    }
    {
        // EOU 蚁后固定不动，死亡触发团队判负。
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_queen_max_health;
        proto.m_base_stats.armor = game_config::eou_queen_armor;
        proto.m_base_stats.damage = game_config::eou_queen_damage;
        proto.m_base_stats.radius = game_config::eou_queen_radius;
        proto.m_base_stats.mass = game_config::eou_queen_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouQueen, CEouQueenMob>(std::move(proto), EMobType::QueenAnt))
        {
            error = "Failed to register eou queen prototype";
            return false;
        }
    }
    {
        // EOU 兵蚁由孵化格产生，使用 SoldierAnt 视觉与独立战斗配置。
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::eou_soldier_max_health;
        proto.m_base_stats.armor = game_config::eou_soldier_armor;
        proto.m_base_stats.damage = game_config::eou_soldier_damage;
        proto.m_base_stats.radius = game_config::eou_soldier_radius;
        proto.m_base_stats.mass = game_config::eou_soldier_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouSoldier, CEouSoldierAnt>(std::move(proto), EMobType::SoldierAnt))
        {
            error = "Failed to register eou soldier ant prototype";
            return false;
        }
    }
    return true;
}
