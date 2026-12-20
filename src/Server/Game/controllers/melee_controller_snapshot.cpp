#include "melee_controller_internal.h"

using namespace melee_controller_detail;

void CMeleeController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("target_world_id", m_target_ref.world_id);
    writer.UInt64("target_world_instance_generation", m_target_ref.world_instance_generation);
    writer.Field("target_id", m_target_ref.id);
    writer.UInt64("target_generation", m_target_ref.generation);
    writer.Field("target_pos", m_target_pos);
    writer.Field("target_radius", m_target_radius);
    writer.Field("change_target_count", m_change_target_count);
    writer.Field("target_los_check_timer", m_target_los_check_timer);
    writer.Field("has_random_target_pos", m_has_random_target_pos);
    writer.Field("random_idle", m_random_idle);
    writer.Field("random_idle_timer", m_random_idle_timer);
    writer.Field("wander_progress_anchor", m_wander_progress_anchor);
    writer.Field("wander_progress_timer", m_wander_progress_timer);
    writer.Field("wander_progress_initialized", m_wander_progress_initialized);
    writer.Field("target_scan_cooldown", m_target_scan_cooldown);
    writer.Field("honey_target_scan_cooldown", m_honey_target_scan_cooldown);
}

bool CMeleeController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (version > SnapshotVersion())
    {
        error = "Unsupported melee controller snapshot version " + std::to_string(version);
        return false;
    }
    m_target_ref.world_id = reader.UInt32("target_world_id");
    m_target_ref.world_instance_generation = reader.UInt64("target_world_instance_generation");
    m_target_ref.id = reader.Int("target_id", -1);
    m_target_ref.generation = reader.UInt64("target_generation");
    m_target_pos = reader.Vector2("target_pos");
    m_target_radius = FiniteNonNegative(reader.Float("target_radius", 0.f));
    m_change_target_count =
        FiniteNonNegative(reader.Float("change_target_count", game_config::melee_target_time),
                          game_config::melee_target_time);
    m_target_los_check_timer = FiniteNonNegative(reader.Float("target_los_check_timer"));
    m_has_random_target_pos = reader.Bool("has_random_target_pos");
    m_random_idle = reader.Bool("random_idle");
    m_random_idle_timer = FiniteNonNegative(reader.Float("random_idle_timer"));
    m_wander_progress_anchor = reader.Vector2("wander_progress_anchor", m_target_pos);
    m_wander_progress_timer = FiniteNonNegative(reader.Float("wander_progress_timer"));
    m_wander_progress_initialized = reader.Bool("wander_progress_initialized");
    m_target_scan_cooldown = reader.Int("target_scan_cooldown", -1);
    m_honey_target_scan_cooldown = reader.Int("honey_target_scan_cooldown", -1);
    return true;
}

void CLeafcutterSoldierController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("leaf_piece_target_world_id", m_leaf_piece_target_ref.world_id);
    writer.Field("leaf_piece_target_id", m_leaf_piece_target_ref.id);
    writer.UInt64("leaf_piece_target_generation", m_leaf_piece_target_ref.generation);
    writer.UInt64("leaf_piece_target_world_instance_generation", m_leaf_piece_target_ref.world_instance_generation);
    CaptureCarriedSnapshot(writer);
}

bool CLeafcutterSoldierController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                                   std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_leaf_piece_target_ref.world_id = reader.UInt32("leaf_piece_target_world_id");
    m_leaf_piece_target_ref.id = reader.Int("leaf_piece_target_id", -1);
    m_leaf_piece_target_ref.generation = reader.UInt64("leaf_piece_target_generation");
    m_leaf_piece_target_ref.world_instance_generation = reader.UInt64("leaf_piece_target_world_instance_generation");
    RestoreCarriedSnapshot(reader);
    return true;
}

void CSummonedMeleeController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("owner_id", m_owner_ref.id);
    writer.UInt64("owner_generation", m_owner_ref.generation);
    writer.Field("owner_world_id", m_owner_ref.world_id);
    writer.UInt64("owner_world_instance_generation", m_owner_ref.world_instance_generation);
    writer.Field("persist_after_owner_death", m_persist_after_owner_death);
    writer.Field("owner_lost", m_owner_lost);
    writer.Field("leash", m_leash);
}

bool CSummonedMeleeController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                               std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_owner_ref.id = reader.Int("owner_id", -1);
    m_owner_ref.generation = reader.UInt64("owner_generation");
    m_owner_ref.world_id = reader.UInt32("owner_world_id");
    m_owner_ref.world_instance_generation = reader.UInt64("owner_world_instance_generation");
    m_persist_after_owner_death = reader.Bool("persist_after_owner_death");
    m_owner_lost = reader.Bool("owner_lost");
    m_leash = reader.Bool("leash", true);
    return true;
}

void CSpiderController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("web_timer", m_web_timer);
}

bool CSpiderController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_web_timer = FiniteNonNegative(reader.Float("web_timer"));
    return true;
}

void CHornetSkillActions::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("state", static_cast<int>(m_state));
    writer.Field("state_timer", m_state_timer);
    writer.Field("action_timer", m_action_timer);
    writer.Field("fire_timer", m_fire_timer);
    writer.Field("skill2_orbit_center", m_skill2_orbit_center);
    writer.Field("skill2_orbit_radius", m_skill2_orbit_radius);
    writer.Field("skill2_orbit_angle", m_skill2_orbit_angle);
    writer.Field("skill2_orbit_dir", m_skill2_orbit_dir);
    writer.Field("skill2_remaining_angle", m_skill2_remaining_angle);
    writer.Field("skill2_tangent_dir", m_skill2_tangent_dir);
    writer.Field("action_target_los_timer", m_target_los_check_timer);
    writer.Field("skill3_target_world_id", m_skill3_target_ref.world_id);
    writer.Field("skill3_target_id", m_skill3_target_ref.id);
    writer.UInt64("skill3_target_generation", m_skill3_target_ref.generation);
    writer.UInt64("skill3_target_world_instance_generation", m_skill3_target_ref.world_instance_generation);
    CaptureCarriedSnapshot(writer);
    writer.Field("skill3_launch_pos", m_skill3_launch_pos);
    writer.Field("skill3_launch_direction", m_skill3_launch_direction);
    writer.Field("skill3_captured_prev_skip_tick", m_skill3_captured_prev_skip_tick);
    writer.Field("skill3_has_captured_prev_skip_tick", m_skill3_has_captured_prev_skip_tick);
    writer.Field("skill3_missile_suppressed", m_skill3_missile_suppressed);
}

bool CHornetSkillActions::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                               std::string& error)
{
    if (version > 1) { error = "Unsupported Hornet action snapshot version"; return false; }
    const int state = reader.Int("state");
    m_state = state >= static_cast<int>(EState::Idle) && state <= static_cast<int>(EState::Skill3Charge)
                  ? static_cast<EState>(state)
                  : EState::Idle;
    m_state_timer = FiniteNonNegative(reader.Float("state_timer"));
    m_action_timer = FiniteNonNegative(reader.Float("action_timer"));
    m_fire_timer = FiniteNonNegative(reader.Float("fire_timer"));
    m_skill2_orbit_center = reader.Vector2("skill2_orbit_center");
    m_skill2_orbit_radius = FiniteNonNegative(reader.Float("skill2_orbit_radius"));
    m_skill2_orbit_angle = FiniteOr(reader.Float("skill2_orbit_angle"), 0.f);
    m_skill2_orbit_dir = FiniteOr(reader.Float("skill2_orbit_dir", 1.f), 1.f);
    m_skill2_remaining_angle = FiniteNonNegative(reader.Float("skill2_remaining_angle"));
    m_skill2_tangent_dir = reader.Vector2("skill2_tangent_dir", { 1.f, 0.f });
    m_target_los_check_timer = FiniteNonNegative(reader.Float("action_target_los_timer"));
    m_skill3_target_ref.world_id = reader.UInt32("skill3_target_world_id");
    m_skill3_target_ref.id = reader.Int("skill3_target_id", -1);
    m_skill3_target_ref.generation = reader.UInt64("skill3_target_generation");
    m_skill3_target_ref.world_instance_generation = reader.UInt64("skill3_target_world_instance_generation");
    RestoreCarriedSnapshot(reader);
    m_skill3_launch_pos = reader.Vector2("skill3_launch_pos");
    m_skill3_launch_direction = reader.Vector2("skill3_launch_direction", { 1.f, 0.f });
    m_skill3_captured_prev_skip_tick = reader.Bool("skill3_captured_prev_skip_tick");
    m_skill3_has_captured_prev_skip_tick = reader.Bool("skill3_has_captured_prev_skip_tick");
    m_skill3_missile_suppressed = reader.Bool("skill3_missile_suppressed");
    return true;
}

void CSpecialHornetController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("cycle_phase", m_cycle_phase);
    writer.Field("cycle_attack_count", m_cycle_attack_count);
}

bool CSpecialHornetController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                               std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_cycle_phase = std::clamp(reader.Int("cycle_phase"), 0, 1);
    m_cycle_attack_count = std::max(0, reader.Int("cycle_attack_count"));
    return true;
}

void CBumbleBeeController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("heading", m_heading);
    writer.Field("turn_timer", m_turn_timer);
    writer.Field("wave_timer", m_wave_timer);
    writer.Field("pollen_timer", m_pollen_timer);
    writer.Field("honey_los_check_timer", m_honey_los_check_timer);
    writer.Field("honey_target_scan_cooldown", m_honey_target_scan_cooldown);
    writer.Field("honey_target_world_id", m_honey_target_ref.world_id);
    writer.Field("honey_target_id", m_honey_target_ref.id);
    writer.UInt64("honey_target_generation", m_honey_target_ref.generation);
    writer.UInt64("honey_target_world_instance_generation", m_honey_target_ref.world_instance_generation);
    writer.Field("initialized", m_initialized);
}

bool CBumbleBeeController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (version > SnapshotVersion())
    {
        error = "Unsupported bumble bee controller snapshot version " + std::to_string(version);
        return false;
    }
    m_heading = FiniteOr(reader.Float("heading"), 0.f);
    m_turn_timer = FiniteNonNegative(reader.Float("turn_timer"));
    m_wave_timer = FiniteOr(reader.Float("wave_timer"), 0.f);
    m_pollen_timer = FiniteNonNegative(reader.Float("pollen_timer"));
    m_honey_los_check_timer = FiniteNonNegative(reader.Float("honey_los_check_timer"));
    m_honey_target_scan_cooldown = reader.Int("honey_target_scan_cooldown", -1);
    m_honey_target_ref.world_id = reader.UInt32("honey_target_world_id");
    m_honey_target_ref.id = reader.Int("honey_target_id", -1);
    m_honey_target_ref.generation = reader.UInt64("honey_target_generation");
    m_honey_target_ref.world_instance_generation = reader.UInt64("honey_target_world_instance_generation");
    m_initialized = reader.Bool("initialized");
    return true;
}
