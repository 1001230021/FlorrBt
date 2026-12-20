#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
bool RegisterWorldMobs(std::string& error)
{
    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_queen_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_queen_ant_armor;
        proto.m_base_stats.damage = game_config::mob_queen_ant_damage;
        proto.m_base_stats.radius = game_config::mob_queen_ant_radius;
        proto.m_base_stats.mass = game_config::mob_queen_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CQueenAntController>(); };
        RegisterMobPrototype<EMobType::FireQueenAnt, CQueenAntMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_baby_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_baby_ant_armor;
        proto.m_base_stats.damage = game_config::mob_baby_ant_damage;
        proto.m_base_stats.radius = game_config::mob_baby_ant_radius;
        proto.m_base_stats.mass = game_config::mob_baby_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::BabyTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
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
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::WorkerTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_queen_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_queen_ant_armor;
        proto.m_base_stats.damage = game_config::mob_queen_ant_damage;
        proto.m_base_stats.radius =
            game_config::mob_soldier_ant_radius * game_config::mob_termite_overmind_radius_multiplier;
        proto.m_base_stats.mass =
            game_config::mob_soldier_ant_mass * game_config::mob_termite_overmind_mass_multiplier;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity =
            game_config::default_max_velocity * game_config::mob_termite_overmind_velocity_multiplier;
        proto.m_base_stats.acceleration =
            game_config::default_acceleration * game_config::mob_termite_overmind_velocity_multiplier;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CTermiteOvermindController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::TermiteOvermind, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_leaf_piece_team;
        proto.m_base_stats.max_health = game_config::mob_leaf_piece_health;
        proto.m_base_stats.armor = game_config::mob_leaf_piece_armor;
        proto.m_base_stats.damage = game_config::mob_leaf_piece_damage;
        proto.m_base_stats.radius = game_config::mob_leaf_piece_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass * game_config::mob_leaf_piece_mass_multiplier;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            float min_scale =
                std::min(game_config::mob_leaf_piece_radius_scale_min, game_config::mob_leaf_piece_radius_scale_max);
            float max_scale =
                std::max(game_config::mob_leaf_piece_radius_scale_min, game_config::mob_leaf_piece_radius_scale_max);
            stats.radius *= GetLimitedRng(min_scale, max_scale);
            return ScaleMobStats(stats, rarity);
        };
        RegisterMobPrototype<EMobType::LeafPiece, CLeafPieceMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_ant_hole_team;
        proto.m_base_stats.max_health = game_config::mob_ant_hole_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_hole_armor;
        proto.m_base_stats.damage = game_config::mob_ant_hole_damage;
        proto.m_base_stats.radius = game_config::mob_ant_hole_radius;
        proto.m_base_stats.mass = std::numeric_limits<float>::max();
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(base_stats, rarity);
            stats.mass = std::numeric_limits<float>::max();
            return stats;
        };
        RegisterMobPrototype<EMobType::AntHole, CAntHoleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_spider_team;
        proto.m_base_stats.max_health = game_config::mob_spider_max_health;
        proto.m_base_stats.armor = game_config::mob_spider_armor;
        proto.m_base_stats.damage = game_config::mob_spider_damage;
        proto.m_base_stats.radius = game_config::mob_spider_radius;
        proto.m_base_stats.mass = game_config::mob_spider_mass;
        proto.m_base_stats.horizon = game_config::mob_spider_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_spider_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_spider_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleFixedHorizonMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CSpiderController>(); };
        RegisterMobPrototype<EMobType::Spider, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_sandstorm_team;
        proto.m_base_stats.max_health = game_config::mob_sandstorm_max_health;
        proto.m_base_stats.armor = game_config::mob_sandstorm_armor;
        proto.m_base_stats.damage = game_config::mob_sandstorm_damage;
        proto.m_base_stats.radius = game_config::mob_sandstorm_radius;
        proto.m_base_stats.mass = game_config::mob_sandstorm_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_sandstorm_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_sandstorm_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::Sandstorm, CBasicMob>(std::move(proto));
    }

    {
        SMobStats soldier_ant_stats;
        soldier_ant_stats.max_health = game_config::mob_soldier_ant_max_health;
        soldier_ant_stats.armor = game_config::mob_soldier_ant_armor;
        soldier_ant_stats.damage = game_config::mob_soldier_ant_damage;
        soldier_ant_stats.radius = game_config::mob_soldier_ant_radius;
        soldier_ant_stats.mass = game_config::mob_soldier_ant_mass;
        soldier_ant_stats.horizon = game_config::default_horizon;
        soldier_ant_stats.max_absorb_range = game_config::default_absorb_range;
        soldier_ant_stats.max_velocity = game_config::default_max_velocity;
        soldier_ant_stats.acceleration = game_config::default_acceleration;

        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats = soldier_ant_stats;
        proto.m_base_stats.max_health = game_config::mob_dummy_max_health;
        proto.m_base_stats.mass = std::numeric_limits<float>::max();
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [soldier_ant_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(soldier_ant_stats, rarity);
            stats.max_health = game_config::mob_dummy_max_health;
            stats.mass = std::numeric_limits<float>::max();
            stats.max_velocity = 0.f;
            stats.acceleration = 0.f;
            return stats;
        };
        proto.m_rarity_resolver = [](CGameWorld& world, florrbt::Vector2f pos, ERarity) {
            return world.GetSpawnZoneRarity(pos);
        };
        RegisterMobPrototype<EMobType::Dummy, CDummyMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_ladybug_team;
        proto.m_base_stats.max_health = game_config::mob_normal_ladybug_max_health;
        proto.m_base_stats.armor = game_config::mob_normal_ladybug_armor;
        proto.m_base_stats.damage = game_config::mob_normal_ladybug_damage;
        proto.m_base_stats.radius = game_config::mob_normal_ladybug_radius;
        proto.m_base_stats.mass = game_config::mob_normal_ladybug_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::NormalLadybug, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_player_flower_team;
        proto.m_base_flower_stats.max_health = game_config::mob_player_flower_max_health;
        proto.m_base_flower_stats.armor = game_config::mob_player_flower_armor;
        proto.m_base_flower_stats.damage = game_config::mob_player_flower_damage;
        proto.m_base_flower_stats.radius = game_config::mob_player_flower_radius;
        proto.m_base_flower_stats.mass = game_config::mob_player_flower_mass;
        proto.m_base_flower_stats.horizon = game_config::default_player_flower_horizon;
        proto.m_base_flower_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_flower_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_flower_stats.acceleration = game_config::mob_player_flower_acceleration;
        proto.m_base_flower_stats.petal_rotation_speed = game_config::mob_player_flower_petal_rotation_speed;
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity) {
            SFlowerStats stats = base_stats;
            if (std::isfinite(stats.acceleration) && stats.acceleration > 0.f)
                stats.acceleration *= std::max(0.f, game_config::flower_acceleration_multiplier);
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CPlayerController>(); };
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::PlayerFlower, CPlayerFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_flower_team;
        proto.m_base_flower_stats = NormalFlowerBaseStats();
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            return ScaleFlowerStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMechaFlowerRangedController>(); };
        RegisterMobPrototype<EMobType::MechaFlower, CMechaFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_flower_team;
        proto.m_base_flower_stats = NormalFlowerBaseStats();
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            return ScaleFlowerStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::NormalFlower, CNormalFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::titan_team;
        proto.m_base_flower_stats.max_health = game_config::mob_soldier_ant_max_health;
        proto.m_base_flower_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_flower_stats.damage = game_config::mob_soldier_ant_damage;
        proto.m_base_flower_stats.radius = game_config::mob_soldier_ant_radius;
        proto.m_base_flower_stats.mass = game_config::mob_soldier_ant_mass;
        proto.m_base_flower_stats.horizon = game_config::default_horizon;
        proto.m_base_flower_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_flower_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_flower_stats.acceleration = game_config::default_acceleration;
        proto.m_base_flower_stats.petal_rotation_speed = game_config::mob_normal_flower_petal_rotation_speed;
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            SFlowerStats stats = ScaleFlowerStats(base_stats, rarity);
            const float multiplier = std::max(0.f, game_config::titan_stats_multiplier);
            stats.max_health *= multiplier;
            stats.armor *= multiplier;
            stats.damage *= multiplier;
            stats.mass *= multiplier;
            stats.horizon *= multiplier;
            stats.max_absorb_range *= multiplier;
            stats.max_velocity *= multiplier * std::max(0.f, game_config::titan_speed_multiplier);
            stats.acceleration *= multiplier * std::max(0.f, game_config::titan_speed_multiplier);
            stats.turn_speed *= multiplier;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        proto.m_rarity_resolver = [](CGameWorld& world, florrbt::Vector2f pos, ERarity) {
            return world.GetSpawnZoneRarity(pos);
        };
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::Titan, CTitanFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_summoned_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_summoned_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_summoned_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_summoned_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_summoned_beetle_mass;
        proto.m_base_stats.horizon = game_config::mob_summoned_beetle_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleSummonedMobStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::SummonedBeetle, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_ant_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_ant_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SoldierAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_ant_max_health *
                                       game_config::mob_leafcutter_soldier_health_multiplier;
        proto.m_base_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_ant_damage *
                                   game_config::mob_leafcutter_soldier_damage_multiplier;
        proto.m_base_stats.radius = game_config::mob_soldier_ant_radius *
                                   game_config::mob_leafcutter_soldier_radius_multiplier;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass *
                                 game_config::mob_leafcutter_soldier_mass_multiplier;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CLeafcutterSoldierController>(); };
        RegisterMobPrototype<EMobType::LeafcutterSoldier, CLeafcutterSoldierMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_fire_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_fire_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_fire_ant_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_fire_ant_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_fire_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SoldierFireAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_termite_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_termite_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_termite_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_termite_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_termite_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_termite_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::SoldierTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_summoned_soldier_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_summoned_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_summoned_soldier_ant_damage;
        proto.m_base_stats.radius = game_config::mob_summoned_soldier_ant_radius;
        proto.m_base_stats.mass = game_config::mob_summoned_soldier_ant_mass;
        proto.m_base_stats.horizon = game_config::mob_summoned_soldier_ant_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleSummonedMobStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::SummonedSoldierAnt, CBasicMob>(std::move(proto));
    }

    {
        const auto* original = FindMobPrototype(EMobType::BandageBeetle);
        const auto* beetle = FindMobPrototype(EMobType::SummonedBeetle);
        if (!original || !beetle) { error = "Missing summoned mummy source prototype"; return false; }
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats = original->m_base_stats;
        proto.m_stats_factory = [base = original->m_base_stats, beetle_base = beetle->m_base_stats](ERarity rarity) {
            auto stats = ScaleMobStats(base, rarity);
            stats.radius = ScaleSummonedMobStats(beetle_base, rarity).radius;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SummonedMummy, CBandageBeetleMob>(std::move(proto));
    }
    {
        const auto* original = FindMobPrototype(EMobType::Sandstorm);
        const auto* beetle = FindMobPrototype(EMobType::Beetle);
        if (!original || !beetle) { error = "Missing summoned sandstorm source prototype"; return false; }
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats = original->m_base_stats;
        proto.m_stats_factory = [base = original->m_base_stats, beetle_base = beetle->m_base_stats](ERarity rarity) {
            // 复用召唤物的有界体型曲线，不使用野生沙尘暴的指数半径。
            auto stats=ScaleSummonedMobStats(base, rarity);
            stats.radius=ScaleSummonedMobStats(beetle_base,rarity).radius*2.f;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::SummonedSandstorm, CBasicMob>(std::move(proto));
    }
    return true;
}

} // namespace mob_behavior_detail
