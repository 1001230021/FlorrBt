#pragma once

#include "units.h"

namespace game_config
{
extern size_t network_max_receive_buffer_size;
extern size_t network_max_send_buffer_size;
extern size_t network_receive_chunk_size;
extern size_t network_snapshot_packet_budget;
extern size_t network_snapshot_entity_budget;
extern size_t network_snapshot_mob_budget;
extern size_t network_snapshot_projectile_budget;
extern size_t network_snapshot_misc_budget;
extern size_t network_snapshot_misc_reserve_cap;
extern size_t network_snapshot_backlog_skip_bytes;
extern size_t network_snapshot_backlog_min_bytes;
extern size_t network_snapshot_backlog_packet_multiplier;
extern int network_snapshot_backlog_log_interval;
extern size_t network_snapshot_mob_reserve_cap;
extern size_t network_snapshot_projectile_reserve_cap;
extern float network_snapshot_interval;
extern size_t network_snapshot_worker_count;
extern bool network_parallel_snapshot_build;
extern float network_snapshot_view_radius_multiplier;
extern uint8_t network_petal_type_offset;
extern size_t open_active_spawn_zones_per_tick;
// 静态地图默认创建一个世界实例，garden 和 ant_hel 可单独覆盖。
extern size_t open_world_instances_per_map;
extern size_t garden_world_instances;
extern size_t ant_hel_world_instances;
extern int open_active_spawn_near_player_attempts;
extern float open_active_spawn_near_player_radius;
extern float open_drop_spread_radius;
// 无玩家活跃的高难度区域仍保留少量稀有刷怪预算。
extern size_t open_rare_spawn_zones_per_tick;
extern int open_rare_spawn_rolls_per_zone_tick;
extern float open_rare_spawn_min_difficulty;
// Unique 生物死亡时重复抽取指定次数的 Super 掉落表。
extern int unique_repeat_drop_rolls;
extern float open_initial_spawn_delay;
extern int open_idle_spawn_per_zone_tick;
extern int open_idle_spawn_zones_per_tick;
extern int open_max_spawn_per_zone_tick;
extern size_t open_max_spawn_num;
extern int open_max_zone_spawn_target;
extern int open_max_zone_population;
extern float open_min_spawn_distance;
extern float open_rarity_difficulty_scale;
extern float open_rarity_gaussian_sigma;
// 高出栖息地两档的生物显著压低附近自然刷新率，但保留非零恢复机会。
extern float open_dominant_mob_range;
extern float open_dominant_mob_rate_strength;
extern float open_dominant_mob_min_rate;
extern float open_dominant_mob_level_penalty;
extern float open_spawn_interval;
extern float open_spawn_wave_period;
extern float open_spawn_wave_min_multiplier;
extern float open_spawn_wave_max_multiplier;
extern float open_spawn_density_area;
extern int open_spawn_position_attempts;
extern float open_spawn_query_radius;
extern float open_spawn_x;
extern float open_spawn_y;
extern float pi;
extern float player_input_axis_max;
extern int player_level_max;
extern int player_talent_point_base_gain;
extern int player_talent_point_minor_bonus;
extern int player_talent_point_minor_level_interval;
extern int player_talent_point_major_bonus;
extern int player_talent_point_major_level_interval;
// 用于表示满幅模拟输入的目标偏移，不代表寻路终点。
extern float player_move_target_distance;
extern float player_respawn_x;
extern float player_respawn_y;
extern int port;
extern int console_repeat_max_count;
extern float console_mute_default_seconds;
extern std::string report_deepseek_api_key;
extern std::string report_deepseek_api_url;
extern std::string report_deepseek_model;
extern int report_invalid_disable_count;
extern float report_keyword_base_mute_seconds;
extern float report_scan_window_seconds;
extern std::string rcon_password;
extern size_t rcon_generated_password_length;
extern float server_fixed_dt;
extern bool weather_diurnal_enabled;
// 一个完整虚拟昼夜所需的模拟秒数。
extern float weather_diurnal_day_duration;
extern float weather_diurnal_start_time;
// 天气强度从 0 过渡到 1 所需秒数，速率为时长的倒数。
extern float weather_diurnal_transition_duration;
extern float slow_tick_profile_ms;
extern float simulation_active_view_radius_cap;
extern bool world_tick_phase_profile_enabled;
extern bool world_tick_telemetry_enabled;
extern float world_tick_budget_ms;
extern float spatial_grid_cell_size;
extern float spatial_grid_large_radius_cell_multiplier;
extern float spatial_grid_large_radius_horizon_multiplier;
extern float stats_default_mob_radius;
extern float stats_default_mob_horizon;
extern float stats_default_mob_max_velocity;
extern float stats_default_mob_acceleration;
extern float stats_default_flower_petal_attraction_range;
extern float stats_default_flower_petal_rotation_speed;
extern float stats_default_petal_damage;
extern float stats_default_petal_health;
extern float stats_default_petal_preload;
extern float stats_default_petal_radius;
extern float stats_default_petal_reload;
extern int stats_default_petal_copy;
extern float timeout_protection_seconds;
extern float titan_forge_cooldown_seconds;
extern float titan_forge_range;
extern int titan_petal_slot_count;
extern float titan_speed_multiplier;
extern float titan_stats_multiplier;
extern int titan_team;
extern float titan_unique_refresh_seconds;
extern bool gui_console_enabled;
extern float flower_cogwheel_moving_fraction_min;
extern float flower_revive_min_health;
extern float pincer_speed_multiplier_higher_rarity;
extern float pincer_speed_multiplier_same_rarity;
extern float pincer_speed_multiplier_lower_rarity;
extern float web_spider_slow_reduction_multiplier;
extern float blood_sacrifice_inner_star_radius;
extern float blood_sacrifice_outer_star_radius_multiplier;
extern float blood_sacrifice_radius_scale_min;
extern float blood_sacrifice_radius_scale_max;
extern float blood_sacrifice_fade_duration_min;
extern float blood_sacrifice_fade_duration_max;
extern float blood_sacrifice_min_phase_duration;
extern float blood_sacrifice_spawn_progress;
extern int checkpoint_check_interval_ticks;
extern int checkpoint_death_protection_max;
extern int checkpoint_spawn_attempts;
extern float checkpoint_respawn_mob_separation_skin;
extern int checkpoint_respawn_safety_angles;
extern int checkpoint_respawn_safety_rings;
extern float checkpoint_respawn_search_step_min;
extern float checkpoint_respawn_search_step_radius_multiplier;
extern int entity_max_hits_per_tick;
extern int entity_max_physical_hits_per_tick;
extern int entity_mob_mob_hits_per_tick;
extern int entity_petal_mob_hit_multiplier;
extern float entity_hit_spacing_min;
extern float entity_hit_spacing_radius_multiplier;
extern float entity_projectile_contact_skin;
extern int entity_wall_push_passes;
extern float entity_wall_query_slop;
extern float mob_wall_collision_radius_multiplier;
extern float drop_merge_distance_radius_multiplier;
extern int gameworld_transfer_spawn_position_attempts;
extern float gameworld_wall_contact_skin;
extern float gameworld_wall_contact_radius_multiplier;
extern float gameworld_wall_normal_probe_distance;
extern float gameworld_wall_point_test_epsilon;
extern float gameworld_wall_stuck_velocity;
extern float gameworld_wall_swept_query_padding;
extern unsigned int gui_console_character_size;
extern unsigned int gui_console_framerate_limit;
extern float gui_console_box_outline_thickness;
extern float gui_console_cursor_width;
extern float gui_console_input_height;
extern float gui_console_input_text_y_offset;
extern float gui_console_line_spacing;
extern size_t gui_console_max_lines;
extern float gui_console_min_scroll_thumb_height;
extern float gui_console_output_first_line_y_padding_multiplier;
extern float gui_console_output_height_padding_multiplier;
extern float gui_console_output_text_x_padding_multiplier;
extern float gui_console_padding;
extern float gui_console_prompt_y_offset;
extern float gui_console_scroll_wheel_lines;
extern float gui_console_scrollbar_edge_inset;
extern float gui_console_scrollbar_height_inset;
extern float gui_console_scrollbar_width;
extern float gui_console_selection_min_width;
extern float gui_console_selection_x_padding_multiplier;
extern float gui_console_selection_y_offset;
extern float gui_console_selection_width_padding_multiplier;
extern float gui_console_text_height_padding;
extern float gui_console_text_wrap_padding_multiplier;
extern unsigned int gui_console_window_height;
extern unsigned int gui_console_window_width;
// Honey 为最高优先级诱饵，每帧检查，不受普通随机目标扫描周期限制。
extern int honey_target_scan_interval_ticks;
extern size_t melee_target_los_candidate_limit;
extern float melee_target_los_recheck_interval;
extern float mob_ant_hole_rarity_low_one_base_weight;
extern float mob_ant_hole_rarity_low_one_level_decay;
extern float mob_ant_hole_rarity_low_one_min_weight;
extern float mob_ant_hole_rarity_low_two_weight;
extern float mob_ant_hole_rarity_same_base_weight;
extern float mob_ant_hole_rarity_same_level_decay;
extern float mob_ant_hole_rarity_same_min_weight;
extern float mob_ant_hole_spawn_offset;
extern float mob_ant_hole_spawn_velocity_min;
extern float mob_ant_hole_spawn_velocity_radius_multiplier;
extern float mob_ant_hole_wave1_health_fraction;
extern int mob_ant_hole_wave1_baby_ants;
extern int mob_ant_hole_wave1_worker_ants;
extern int mob_ant_hole_wave1_soldier_ants;
extern float mob_ant_hole_wave2_health_fraction;
extern int mob_ant_hole_wave2_baby_ants;
extern int mob_ant_hole_wave2_worker_ants;
extern int mob_ant_hole_wave2_soldier_ants;
extern float mob_ant_hole_wave3_health_fraction;
extern int mob_ant_hole_wave3_baby_ants;
extern int mob_ant_hole_wave3_worker_ants;
extern int mob_ant_hole_wave3_soldier_ants;
extern float mob_ant_hole_wave4_health_fraction;
extern int mob_ant_hole_wave4_baby_ants;
extern int mob_ant_hole_wave4_worker_ants;
extern int mob_ant_hole_wave4_soldier_ants;
extern bool mob_ant_hole_wave4_spawn_queen;
extern float mob_bandage_min_revive_health;
extern float mob_bee_wave_near_factor_min;
extern float mob_bee_wave_near_range_min;
extern float mob_bee_wave_near_range_radius_multiplier;
extern float mob_bumblebee_wave_strength_multiplier;
extern float mob_bumblebee_wander_horizon_min;
extern float mob_bumblebee_wander_horizon_velocity_multiplier;
extern float mob_dummy_damage_report_interval;
extern float mob_dummy_damage_session_timeout;
extern float mob_dummy_max_health;
extern float mob_health_scale_common;
extern float mob_health_scale_unusual;
extern float mob_health_scale_rare;
extern float mob_health_scale_epic;
extern float mob_health_scale_legendary;
extern float mob_health_scale_mythic;
extern float mob_health_scale_ultra;
extern float mob_health_scale_super;
extern float mob_health_scale_eternal;
extern float mob_health_scale_primordial;
inline float GetMobHealthScaleForLevel(int level)
{
    switch (std::clamp(level, 1, 10))
    {
    case 1:
        return mob_health_scale_common;
    case 2:
        return mob_health_scale_unusual;
    case 3:
        return mob_health_scale_rare;
    case 4:
        return mob_health_scale_epic;
    case 5:
        return mob_health_scale_legendary;
    case 6:
        return mob_health_scale_mythic;
    case 7:
        return mob_health_scale_ultra * 1.25f;
    case 8:
        return mob_health_scale_super * 1.25f * 1.5f;
    case 9:
        return mob_health_scale_eternal * 1.25f * 1.5f * 1.2f;
    case 10:
        return mob_health_scale_primordial * 1.25f * 1.5f * 1.2f;
    default:
        return mob_health_scale_common;
    }
}
inline float GetMobMassScaleForLevel(int level)
{
    // 质量曲线已预计算，生物、导弹和 Wax 共用同一组值，避免运行时递推产生分歧。
    static constexpr std::array<float, 10> mass_scale_by_level = {
        1.0f,
        6.71632444f,
        16.87591626f,
        34.92121724f,
        66.95391891f,
        123.78379897f,
        224.55233880f,
        403.13891370f,
        719.48184252f,
        1279.57744466f,
    };
    const int clamped_level = std::clamp(level, 1, static_cast<int>(mass_scale_by_level.size()));
    return mass_scale_by_level[static_cast<size_t>(clamped_level - 1)];
}
extern float mob_hornet_attack_range_radius_multiplier;
extern float mob_hornet_horizon_lifetime_multiplier;
extern float mob_hornet_missile_close_range_squared_multiplier;
extern float mob_hornet_missile_speed_level_step;
extern float mob_hornet_rear_spawn_radius_multiplier;
extern int mob_hornet_skill1_min_nearby_players;
extern float mob_hornet_skill1_players_per_summon;
extern float mob_hornet_skill1_spawn_distance_max_radius_multiplier;
extern float mob_hornet_skill1_spawn_distance_min_radius_multiplier;
extern float mob_hornet_skill1_spawn_distance_safe_radius_multiplier;
extern int mob_hornet_skill1_spawn_position_attempts;
extern float mob_hornet_skill1_summon_rounding_offset;
extern float mob_hornet_skill1_eternal_chance;
extern float mob_hornet_skill1_super_chance_after_eternal;
extern float mob_hornet_skill1_super_chance;
extern float mob_hornet_skill2_arc_pi_multiplier;
extern float mob_hornet_skill2_move_speed_multiplier;
// 环形弹幕轨道半径为施法者身体半径的 3/4。
extern float mob_hornet_skill2_orbit_radius_multiplier;
extern float mob_hornet_skill3_cast_chance;
extern float mob_hornet_skill3_grab_range_radius_multiplier;
extern float mob_hornet_stop_distance;
extern float mob_rock_attack_flash_duration;
extern float mob_rock_attack_super_cooldown;
extern int mob_rock_attack_super_min_spawns;
extern int mob_rock_attack_super_max_spawns;
extern float mob_rock_attack_super_mythic_weight;
extern float mob_rock_attack_super_ultra_weight;
extern float mob_rock_attack_eternal_cooldown;
extern int mob_rock_attack_eternal_min_spawns;
extern int mob_rock_attack_eternal_max_spawns;
extern float mob_rock_attack_eternal_mythic_weight;
extern float mob_rock_attack_eternal_ultra_weight;
extern float mob_rock_attack_eternal_super_weight;
extern float mob_rock_attack_primordial_cooldown;
extern int mob_rock_attack_primordial_min_spawns;
extern int mob_rock_attack_primordial_max_spawns;
extern float mob_rock_attack_primordial_mythic_weight;
extern float mob_rock_attack_primordial_ultra_weight;
extern float mob_rock_attack_primordial_super_weight;
extern float mob_rock_attack_primordial_eternal_weight;
extern int mob_rock_eternal_cap;
extern int mob_rock_spawn_position_attempts;
extern float mob_rock_spawn_radius_multiplier;
extern int mob_rock_super_cap;
extern int mob_rock_ultra_cap;
extern float mob_rock_radius_random_min;
extern float mob_rock_radius_random_max;
extern float mob_bubble_attack_flash_duration;
extern float mob_bubble_attack_cooldown;
extern int mob_bubble_spawn_position_attempts;
extern float mob_bubble_spawn_radius_multiplier;
extern float mob_bubble_radius_random_min;
extern float mob_bubble_radius_random_max;
extern float mob_projectile_base_mass;
inline float GetMobProjectileMassForLevel(int level)
{
    return mob_projectile_base_mass * GetMobMassScaleForLevel(level);
}
extern float mob_stop_damping_ticks_per_second;
extern float mob_summoned_rarity_linear_scale;
extern float mob_summoned_mass_multiplier;
extern float mob_summoned_mass_bonus_multiplier;
extern float mob_summoned_radius_bonus_multiplier;
extern size_t network_rcon_max_reply_lines;
extern float open_loot_min_damage_rate_above_ultra;
extern float open_loot_min_damage_rate_normal;
extern size_t open_controller_max_squad_size;
extern float open_squad_loot_damage_range;
extern size_t server_max_saved_chats;
// 保留旧配置名；该值表示柔性接触传递的相对法向速度比例，普通生物取 1。
extern float world_mob_overlap_velocity_retention;
extern float world_mob_overlap_weak_push;
// 花朵接触的位置修正率限制在 [0,1]，避免过度推开造成弹跳。
extern float mob_overlap_push_multiplier;
// 非花朵生物采用较柔和的分离，使多个攻击者能贴近花朵。
extern float nonflower_mob_overlap_push_multiplier;
// 碰撞权重按质量指数计算，不改基础质量和 Web 的质量计算。
extern float mob_contact_mass_exponent;
// 压力迭代只传递速度，位置与伤害各结算一次。
extern int mob_contact_velocity_passes;
extern std::uint64_t config_revision;
inline std::uint64_t GetConfigRevision() { return config_revision; }

inline void AdvanceConfigRevision()
{
    ++config_revision;
    if (config_revision == 0) ++config_revision;
}
}
