#include "mob_behavior_internal.h"

namespace mob_behavior_detail
{
void RegisterCommonMobs()
{
    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_beetle_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_beetle_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(base_stats, rarity);
            SMobStats soldier_stats;
            soldier_stats.mass = game_config::mob_soldier_ant_mass;
            stats.mass = ScaleMobStats(soldier_stats, rarity).mass * 10.f;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::Beetle, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bandage_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_bandage_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_bandage_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_bandage_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_bandage_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_bandage_beetle_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_beetle_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::BandageBeetle, CBandageBeetleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bee_team;
        proto.m_base_stats.max_health = game_config::mob_bee_max_health;
        proto.m_base_stats.armor = game_config::mob_bee_armor;
        proto.m_base_stats.damage = game_config::mob_bee_damage;
        proto.m_base_stats.radius = game_config::mob_bee_radius;
        proto.m_base_stats.mass = game_config::mob_bee_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::Bee, CBeeMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CFireflyController>(); };
        RegisterMobPrototype<EMobType::Firefly, CFireflyMob>(std::move(proto));
    }

    {
        // 魔法变体沿用普通萤火虫的属性与召唤限制，仅替换召唤类型。
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) {
            return std::make_unique<CFireflyController>(EMobType::MagicFirefly);
        };
        RegisterMobPrototype<EMobType::MagicFirefly, CFireflyMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_larva_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_larva_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_larva_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_larva_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_larva_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_firefly_larva_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_firefly_larva_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_firefly_larva_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CFireflyLarvaController>(); };
        proto.m_segment_count_factory = [](ERarity rarity) {
            const float rank = GetRaritySortRank(rarity);
            if (rank <= GetRaritySortRank(ERarity::Epic)) return 3; // 含头部共四节。
            if (rank < GetRaritySortRank(ERarity::Super)) return 4; // 含头部共五节。
            return 5; // 含头部共六节。
        };
          proto.m_segment_type_factory = [](int) { return ToMobType(EModMobType::FireflyLarvaBody); };
          proto.m_segment_visual_variant_factory = [](int index, int body_count) -> std::uint8_t {
              if (index <= 0) return static_cast<std::uint8_t>(EFireflyLarvaVisualVariant::Head);
              if (index >= body_count) return static_cast<std::uint8_t>(EFireflyLarvaVisualVariant::Tail);
              // 体节变体保留实际顺序，客户端据此选择交替贴图并从尾到头绘制。
              return static_cast<std::uint8_t>(std::clamp(
                  index, static_cast<int>(EFireflyLarvaVisualVariant::Thorax),
                  static_cast<int>(EFireflyLarvaVisualVariant::Tail) - 1));
          };
        proto.m_constrain_segment_chain = true;
        proto.m_share_segment_health = true;
        proto.m_segment_center_distance_radius_scale =
            game_config::mob_firefly_larva_segment_distance_radius_scale;
        proto.m_segment_max_turn_radians = game_config::mob_firefly_larva_max_turn_radians;
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::FireflyLarva, CFireflyLarvaHeadMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_larva_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_larva_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_larva_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_larva_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_larva_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_firefly_larva_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_firefly_larva_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_firefly_larva_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_after_create = [](CMobBase& mob, ERarity) { mob.AddTag(EEntityTag::NoDefeatRewards); };
        proto.m_allow_skip_tick = false;
        RegisterModMob<EModMobType::FireflyLarvaBody, CFireflyLarvaBodyMob>(
            std::move(proto), EMobType::FireflyLarva);
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_hornet_team;
        proto.m_base_stats.max_health = game_config::mob_hornet_max_health;
        proto.m_base_stats.armor = game_config::mob_hornet_armor;
        proto.m_base_stats.damage = game_config::mob_hornet_damage;
        proto.m_base_stats.radius = game_config::mob_hornet_radius;
        proto.m_base_stats.mass = game_config::mob_hornet_mass;
        proto.m_base_stats.horizon = game_config::mob_hornet_missile_speed * game_config::default_missile_lifetime *
                                     game_config::mob_hornet_horizon_lifetime_multiplier;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_hornet_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_hornet_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleHornetStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity rarity) -> std::unique_ptr<IController> {
            if (SupportsMobSkillAtLeast(rarity, ERarity::Super))
                return std::make_unique<CSpecialHornetController>();
            return std::make_unique<CHornetRangedController>();
        };
        RegisterMobPrototype<EMobType::Hornet, CHornetMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_dandelion_team;
        proto.m_base_stats.max_health = game_config::mob_dandelion_max_health;
        proto.m_base_stats.armor = game_config::mob_dandelion_armor;
        proto.m_base_stats.damage = game_config::mob_dandelion_damage;
        proto.m_base_stats.radius = game_config::mob_dandelion_radius;
        proto.m_base_stats.mass = game_config::mob_dandelion_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_dandelion_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_dandelion_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        // 蒲公英保持被动，但半径与质量仍参与物理。
        RegisterMobPrototype<EMobType::Dandelion, CDandelionMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bumblebee_team;
        proto.m_base_stats.max_health = game_config::mob_bumblebee_max_health;
        proto.m_base_stats.armor = game_config::mob_bumblebee_armor;
        proto.m_base_stats.damage = game_config::mob_bumblebee_damage;
        proto.m_base_stats.radius = game_config::mob_bumblebee_radius;
        proto.m_base_stats.mass = game_config::mob_bumblebee_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bumblebee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bumblebee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CBumbleBeeController>(); };
        RegisterMobPrototype<EMobType::BumbleBee, CBeeMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_rock_team;
        proto.m_base_stats.max_health = game_config::mob_rock_max_health_max;
        proto.m_base_stats.armor = game_config::mob_rock_armor;
        proto.m_base_stats.damage = game_config::mob_rock_damage;
        proto.m_base_stats.radius = game_config::mob_rock_radius;
        proto.m_base_stats.mass = game_config::mob_rock_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            float min_health = std::min(game_config::mob_rock_max_health_min, game_config::mob_rock_max_health_max);
            float max_health = std::max(game_config::mob_rock_max_health_min, game_config::mob_rock_max_health_max);
            stats.max_health = GetLimitedRng(min_health, max_health);
            stats.radius *=
                GetLimitedRng(game_config::mob_rock_radius_random_min, game_config::mob_rock_radius_random_max);
            return ScaleMobStats(stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRockAttackOnDamagedController>(); };
        RegisterMobPrototype<EMobType::Rock, CRockMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bubble_team;
        proto.m_base_stats.max_health = game_config::mob_bubble_max_health;
        proto.m_base_stats.armor = game_config::mob_bubble_armor;
        proto.m_base_stats.damage = game_config::mob_bubble_damage;
        proto.m_base_stats.radius = game_config::mob_bubble_radius;
        proto.m_base_stats.mass = game_config::mob_bubble_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            stats.radius *= GetLimitedRng(game_config::mob_bubble_radius_random_min,
                                          game_config::mob_bubble_radius_random_max);
            return ScaleMobStats(stats, rarity);
        };
        // 障碍生物沿用岩石控制器，Super 及以上受击反击。
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRockAttackOnDamagedController>(); };
        RegisterMobPrototype<EMobType::Bubble, CBubbleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_crab_team;
        proto.m_base_stats.max_health = game_config::mob_crab_max_health;
        proto.m_base_stats.armor = game_config::mob_crab_armor;
        proto.m_base_stats.damage = game_config::mob_crab_damage;
        proto.m_base_stats.radius = game_config::mob_crab_radius;
        proto.m_base_stats.mass = game_config::mob_crab_mass;
        proto.m_base_stats.horizon = game_config::mob_crab_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_crab_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_crab_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CCrabController>(); };
        RegisterMobPrototype<EMobType::Crab, CCrabMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_jellyfish_team;
        proto.m_base_stats.max_health = game_config::mob_jellyfish_max_health;
        proto.m_base_stats.armor = game_config::mob_jellyfish_armor;
        proto.m_base_stats.damage = game_config::mob_jellyfish_damage;
        proto.m_base_stats.radius = game_config::mob_jellyfish_radius;
        proto.m_base_stats.mass = game_config::mob_jellyfish_mass;
        proto.m_base_stats.horizon = game_config::mob_jellyfish_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_jellyfish_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_jellyfish_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CJellyfishController>(); };
        RegisterMobPrototype<EMobType::Jellyfish, CJellyfishMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_baby_ant_team;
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
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::BabyAnt, CBasicMob>(std::move(proto));
    }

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
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::WorkerAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_queen_ant_team;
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
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CQueenAntController>(); };
        RegisterMobPrototype<EMobType::QueenAnt, CQueenAntMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_ant_egg_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::AntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_fire_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::FireAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_termite_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return TermiteStats(ScaleAntEggStats(base_stats, rarity));
        };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::TermiteEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_queen_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::QueenAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_fire_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::QueenFireAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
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
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::BabyFireAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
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
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::WorkerFireAnt, CBasicMob>(std::move(proto));
    }
}

} // namespace mob_behavior_detail
