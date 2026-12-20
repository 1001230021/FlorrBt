#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CBubbleMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("attack_cooldown_timer", m_attack_cooldown_timer);
    writer.Field("attack_flash_timer", m_attack_flash_timer);
}

bool CBubbleMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_attack_cooldown_timer = FiniteNonNegative(reader.Float("attack_cooldown_timer", m_attack_cooldown_timer));
    m_attack_flash_timer = FiniteNonNegative(reader.Float("attack_flash_timer", m_attack_flash_timer));
    return true;
}

void CBubbleMob::OnTickActions(float dt)
{
    CAttackableBasicMob::OnTickActions(dt);
    m_attack_cooldown_timer = std::max(0.f, m_attack_cooldown_timer - dt);
    m_attack_flash_timer = std::max(0.f, m_attack_flash_timer - dt);
    m_attacking = m_attack_flash_timer > 0.f;
    m_defending = false;
}

void CBubbleMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    float old_health = Health();
    CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
    if (old_health > Health() && old_health > 0.f && CanUseSkillTier(ERarity::Super))
        TryAttack(attacker);
}

bool CBubbleMob::TryAttack(CEntity*)
{
    if (m_attack_cooldown_timer > 0.f) return false;
    if (!CanUseSkillTier(ERarity::Super)) return false;
    if (!TrySpawnBubble()) return false;
    m_attack_cooldown_timer = game_config::mob_bubble_attack_cooldown;
    m_attack_flash_timer = std::max(game_config::server_fixed_dt, game_config::mob_bubble_attack_flash_duration);
    m_attacking = true;
    return true;
}

bool CBubbleMob::TrySpawnBubble()
{
    CGameWorld* world = GameWorld();
    if (!world) return false;

    // 召唤降低两档并至少为 Common；Primordial 特例召唤 Super，Unique 与 Eternal 视作同档。
    ERarity child_rarity;
    if (GetRarity() == ERarity::Primordial)
        child_rarity = ERarity::Super;
    else
        child_rarity = static_cast<ERarity>(
            std::max(static_cast<int>(ERarity::Common), static_cast<int>(GetRarity()) - 2));

    for (int attempt = 0; attempt < std::max(1, game_config::mob_bubble_spawn_position_attempts); ++attempt)
    {
        float angle = GetLimitedRng(-game_config::pi, game_config::pi);
        float distance =
            GetLimitedRng(game_config::entity_collision_epsilon,
                          std::max(game_config::entity_collision_epsilon,
                                   Radius() * game_config::mob_bubble_spawn_radius_multiplier));
        florrbt::Vector2f pos = Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * distance;

        auto bubble = CreateMob(EMobType::Bubble, world, pos, child_rarity);
        if (!bubble) continue;
        bubble->SetTeam(Team());
        if (world->CircleBlockedByWall(pos, bubble->WallCollisionRadius())) continue;
        return world->InsertEntity(std::move(bubble)) != nullptr;
    }
    return false;
}

void CDummyMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("anchor_pos", m_anchor_pos);
    CJsonOwner reports = MakeJsonArray();
    for (const SDummyDamageReport& report : m_reports)
    {
        CJsonOwner value = MakeJsonObject();
        CSnapshotWriter value_writer(value.get());
        value_writer.Field("player_id", report.session.id);
        value_writer.UInt64("session_generation", report.session.generation);
        value_writer.Field("account", report.session.account);
        value_writer.Field("total_damage", report.total_damage);
        value_writer.Field("elapsed_time", report.elapsed_time);
        value_writer.Field("idle_time", report.idle_time);
        value_writer.Field("report_timer", report.report_timer);
        value_writer.Field("pending", report.pending);
        AppendJson(reports.get(), value.release());
    }
    writer.Node("reports", reports.release());
}

bool CDummyMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_anchor_pos = reader.Vector2("anchor_pos", m_anchor_pos);
    m_reports.clear();
    const json_t* reports = reader.Node("reports");
    if (!json_is_array(reports)) return true;

    const size_t count = std::min(json_array_size(reports), max_runtime_snapshot_entries);
    m_reports.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        CSnapshotReader value(json_array_get(reports, i));
        SDummyDamageReport report;
        // 旧统计缺少会话身份，不能推测其归属。
        if (!value.Has("session_generation")) continue;
        report.session = {value.UInt32("player_id"), value.UInt64("session_generation"), value.String("account")};
        report.total_damage = value.Float("total_damage");
        report.elapsed_time = value.Float("elapsed_time");
        report.idle_time = value.Float("idle_time");
        report.report_timer = value.Float("report_timer");
        report.pending = value.Bool("pending");
        if (!report.session.id || !report.session.generation || report.session.generation == UINT64_MAX ||
            report.session.account.empty() || !std::isfinite(report.total_damage) || report.total_damage < 0.f ||
            !std::isfinite(report.elapsed_time) || report.elapsed_time < 0.f ||
            !std::isfinite(report.idle_time) || report.idle_time < 0.f ||
            !std::isfinite(report.report_timer) || report.report_timer < 0.f)
        { error = "木桩统计身份或数值无效"; return false; }
        m_reports.push_back(std::move(report));
    }
    return true;
}

void CDummyMob::OnTickIntent(float dt)
{ if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt); }

void CDummyMob::OnTickMotion(float)
{
    Pos() = m_anchor_pos;
    PrevPos() = m_anchor_pos;
    m_vel = { 0.f, 0.f };
    Health() = DummyMaxHealth();
}

void CDummyMob::OnTickEffects(float dt)
{
    CBasicMob::OnTickEffects(dt);
    TickDamageReports(dt);
}

void CDummyMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
    if (dmg <= 0.f) return;
    if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

    if (GameWorld()) GameWorld()->RecordCombatDamage(*this, dmg, dmg_type, attacker);

    CGameContext* context = GameContext();
    CPlayer* player = context ? context->FindPlayerFromEntity(attacker) : nullptr;
    if (player && player->IsAuthenticated())
    {
        SDummyDamageReport& report = GetReport(player->SessionRef(), attacker);
        if (report.idle_time > game_config::mob_dummy_damage_session_timeout)
        {
            report.total_damage = 0.f;
            report.elapsed_time = 0.f;
            report.report_timer = DummyInitialReportDelay(attacker);
        }
        report.total_damage += dmg;
        report.idle_time = 0.f;
        report.pending = true;
    }

    if (m_p_controller) m_p_controller->OnDamaged(this, attacker);
    CancelDestroy();
    Health() = DummyMaxHealth();
}

float CDummyMob::DummyMaxHealth() const
{
    const SMobStats* stats = GetFinalStats();
    return stats ? std::max(1.f, stats->max_health) : game_config::mob_dummy_max_health;
}

CDummyMob::SDummyDamageReport& CDummyMob::GetReport(const SPlayerSessionRef& session, const CEntity* attacker)
{
    auto it = std::find_if(m_reports.begin(), m_reports.end(),
                           [&session](const SDummyDamageReport& report) { return report.session == session; });
    if (it != m_reports.end()) return *it;

    SDummyDamageReport report;
    report.session = session;
    report.report_timer = DummyInitialReportDelay(attacker);
    m_reports.push_back(report);
    return m_reports.back();
}

void CDummyMob::TickDamageReports(float dt)
{
    for (SDummyDamageReport& report : m_reports)
    {
        report.elapsed_time += dt;
        report.idle_time += dt;
        if (report.report_timer > 0.f) report.report_timer = std::max(0.f, report.report_timer - dt);
        if (!report.pending || report.report_timer > 0.f) continue;

        const float elapsed = std::max(game_config::server_fixed_dt, report.elapsed_time);
        SendDummyDamageReport(GameContext(), report.session, report.total_damage, report.total_damage / elapsed);
        report.pending = false;
        report.report_timer = game_config::mob_dummy_damage_report_interval;
    }

    m_reports.erase(std::remove_if(m_reports.begin(), m_reports.end(),
                                   [](const SDummyDamageReport& report) {
                                       return report.idle_time > game_config::mob_dummy_damage_session_timeout &&
                                              !report.pending;
                                   }),
                    m_reports.end());
}

void CLeafPieceMob::OnTickEffects(float dt)
{
    CBasicMob::OnTickEffects(dt);
    if (IsMarkedForDes() || Health() <= 0.f) return;

    const SMobStats* stats = GetFinalStats();
    if (!stats || stats->max_health <= 0.f) return;

    float regen = LeafPieceRegenPerSecond(GetRarity()) * GetMedicMultiplier(this);
    if (regen <= 0.f) return;

    Health() = std::min(stats->max_health, Health() + regen * dt);
}

void CLeafcutterSoldierMob::OnTickConstraints(float dt)
{
    CBasicMob::OnTickConstraints(dt);
    auto* pickup = GetPickupController();
    if (pickup) pickup->SyncCarriedTransform(this);
}

} // namespace mob_behavior_detail
