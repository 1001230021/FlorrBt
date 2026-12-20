#include "expansion_mobs.h"
#include "../../../Shared/mob_skill_rules.h"
#include "../../../Shared/mob_spawn_size.h"
#include "../../../Shared/wasp_missile_geometry.h"
#include "../controllers/expansion_controller.h"
#include "../controllers/expansion_rules.h"
#include "../controllers/ranged_motion.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../game_services.h"
#include "../player.h"
#include "../state_zone.h"
#include "../states/states.h"
#include "../../HotReload/snapshot_archive.h"
#include "flower.h"
#include "ghost_flower.h"
#include "../controllers/ghost_controller.h"
#include "petals/petal.h"
#include "petals/expansion_petals.h"
#include "petals/petal_slot.h"
#include <numbers>
#include <utility>

CPallidAggregateMob::CPallidAggregateMob(CGameWorld* world, florrbt::Vector2f pos, float radius,
                                         EMobType type, ERarity rarity, const SMobStats& stats)
    : CMob<SMobStats>(world, pos, radius, type, rarity, stats)
{
    RestorePlaneState(EWorldPlane::Pallid, {1.f, EDetachmentPhase::Aggregate, 0.f});
    AddTag(EEntityTag::NoDefeatRewards);
    m_wander_clock = FacingAngle();
}

bool CPallidAggregateMob::CanPhysicallyCollideWith(const CEntity* other) const
{
    const auto* aggregate = dynamic_cast<const CPallidAggregateMob*>(other);
    return aggregate && (!fusion_group || fusion_group != aggregate->fusion_group);
}

void CPallidAggregateMob::RestoreAggregateIntegrity(float integrity)
{
    integrity = std::isfinite(integrity) ? std::clamp(integrity, 0.f, 1.f) : 0.f;
    auto state = Detachment();
    state.value = integrity;
    state.phase = EDetachmentPhase::Aggregate;
    RestorePlaneState(Plane(), state);
    Health() = std::max(0.f, GetFinalStats()->max_health) * integrity;
}

void CPallidAggregateMob::CopyEchoFrom(const CPallidAggregateMob& source)
{
    m_echo_name = source.m_echo_name;
    m_echo_loadout = source.m_echo_loadout;
}

void CPallidAggregateMob::OnTakeDamage(float, CEntity*, EDamageType)
{
    // Integrity is spent only when another entity accepts detachment.
}

void CPallidAggregateMob::TransferTo(CEntity& receiver, float requested)
{
    if (IsDead() || IsMarkedForDes() || !std::isfinite(requested) || requested <= 0.f) return;
    const float available = AggregateIntegrity();
    const double accepted = receiver.TransferDetachment(std::min(available, requested));
    if (!(accepted > 0.0)) return;
    RestoreAggregateIntegrity(static_cast<float>(available - accepted));
    if (AggregateIntegrity() <= 0.f) MarkForDestroy(EEntityRemovalReason::Defeated);
}

void CPallidAggregateMob::Attract(florrbt::Vector2f direction, float impulse)
{
    const float length = Length(direction);
    if (!(length > game_config::entity_collision_epsilon) || !std::isfinite(impulse) || impulse <= 0.f) return;
    impulse = std::min(impulse, attraction_budget);
    attraction_budget -= impulse;
    m_vel += direction / length * impulse;
}

void CPallidAggregateMob::OnTickIntent(float dt)
{
    if (IsPlayerControlled()) { CMob<SMobStats>::OnTickIntent(dt); return; }
    if (IsDead() || IsMarkedForDes() || !GameWorld()) return;
    if (HasNetworkTarget())
    {
        MoveTowards(NetworkTarget(), dt, -1.f, 1.f);
        return;
    }
    m_wander_clock = std::remainder(m_wander_clock + dt * .45f, 2.f * std::numbers::pi_v<float>);
    MoveTowards(Pos() + florrbt::Vector2f{std::cos(m_wander_clock), std::sin(m_wander_clock)} * 90.f, dt);
}

void CPallidAggregateMob::CaptureEcho(const CPlayerFlower& source)
{
    m_echo_name = source.m_name;
    m_echo_loadout.clear();
    const auto& slots = source.GetSlots();
    for (std::size_t i = 0; i < slots.size() && i < 32; ++i)
    {
        const auto& slot = slots[i];
        if (slot.m_p_proto && IsKnownRarity(slot.m_stored_rarity))
            m_echo_loadout.push_back({slot.m_p_proto->m_type, slot.m_stored_rarity, static_cast<int>(i)});
    }
}

void CPallidAggregateMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("wander_clock", m_wander_clock);
    writer.Field("network_target", m_network_target);
    writer.Field("has_network_target", m_has_network_target);
    writer.Field("target_refresh", m_target_refresh);
    writer.Field("echo_name", std::string_view(m_echo_name));
    auto loadout = MakeJsonArray();
    for (const auto& petal : m_echo_loadout)
    {
        auto slot = MakeJsonObject();
        CSnapshotWriter fields(slot.get());
        fields.Field("slot", petal.slot);
        fields.Field("type", static_cast<int>(petal.type));
        fields.Field("rarity", static_cast<int>(petal.rarity));
        AppendJson(loadout.get(), slot.release());
    }
    writer.Node("echo_loadout", loadout.release());
}

bool CPallidAggregateMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CMob<SMobStats>::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_wander_clock = reader.Float("wander_clock");
    if (!std::isfinite(m_wander_clock)) m_wander_clock = 0.f;
    m_network_target = reader.Vector2("network_target");
    m_has_network_target = reader.Bool("has_network_target");
    m_target_refresh = std::clamp(reader.Float("target_refresh"), 0.f, 1.f);
    m_echo_name = reader.String("echo_name");
    m_echo_loadout.clear();
    const auto* slots = reader.Node("echo_loadout");
    for (std::size_t i = 0; i < std::min<std::size_t>(32, json_array_size(slots)); ++i)
    {
        const CSnapshotReader slot(json_array_get(slots, i));
        const int index = slot.Int("slot", -1), type = slot.Int("type", -1);
        const auto rarity = static_cast<ERarity>(slot.Int("rarity"));
        if (index >= 0 && index < 32 && IsKnownPetalTypeId(type) && IsKnownRarity(rarity))
            m_echo_loadout.push_back({static_cast<EPetalType>(type), rarity, index});
    }
    return true;
}

std::unique_ptr<CMobBase> CreatePallidAggregate(CGameWorld& world, florrbt::Vector2f pos, ERarity rarity)
{
    return CreateMob(EModMobType::PallidAggregate, &world, pos, rarity, false);
}

void CapturePallidEcho(CMobBase& aggregate, const CPlayerFlower& source)
{
    if (auto* echo = dynamic_cast<CPallidAggregateMob*>(&aggregate)) echo->CaptureEcho(source);
}

void PopulatePallidTrial(CGameWorld& world, florrbt::Vector2f gate)
{
    if (auto ghost = CreateMob(EMobType::Ghost, &world, gate + florrbt::Vector2f{-160.f, -115.f}, ERarity::Common, false))
    {
        ghost->RestorePlaneState(EWorldPlane::Pallid, {ghost_detachment_value, EDetachmentPhase::Stable, 0.f});
        ghost->AllowSkipTick() = false;
        ghost->AddTag(EEntityTag::NoDefeatRewards);
        world.InsertEntity(std::move(ghost));
    }
    for (const florrbt::Vector2f offset : {florrbt::Vector2f{320.f, -65.f}, {405.f, 80.f}, {420.f, -115.f}})
        if (auto aggregate = CreatePallidAggregate(world, gate + offset, ERarity::Common))
        {
            auto* placed = dynamic_cast<CMobBase*>(world.InsertEntity(std::move(aggregate)));
            if (placed)
                // The trial hive leaves a persistent but self-decaying source;
                // removing the aggregate also removes its live source handle.
                world.DetachmentField().UpsertSource({1, placed->GetHandle()},
                    {EWorldPlane::Pallid, placed->Pos(), 256.f, .03f, 0.f, 0.f});
        }
}


namespace
{
using Vec = florrbt::Vector2f;
TTermiteMoundEntryCallback g_mound_entry = nullptr;
constexpr float pi = std::numbers::pi_v<float>;
Vec Direction(float angle) { return {std::cos(angle), std::sin(angle)}; }
Vec Unit(Vec value) { const float n = Length(value); return n > 0.001f ? value / n : Vec{1.f, 0.f}; }
float Angle(Vec v) { return std::atan2(v.y, v.x); }
float Scale(ERarity rarity) { return std::pow(3.f, static_cast<float>(GetLevel(rarity) - 1)); }
float Safe(float value) { return std::isfinite(value) ? std::max(0.f, value) : 0.f; }
float LeechDrainInterval()
{ return std::isfinite(game_config::server_fixed_dt) && game_config::server_fixed_dt > 0.f ? game_config::server_fixed_dt : .05f; }
ERarity LowerRarity(ERarity rarity, int steps)
{
    constexpr ERarity ranks[]{ERarity::Common, ERarity::Unusual, ERarity::Rare, ERarity::Epic,
        ERarity::Legendary, ERarity::Mythic, ERarity::Ultra, ERarity::Super, ERarity::Eternal, ERarity::Primordial};
    return ranks[std::clamp(GetLevel(rarity) - 1 - steps, 0, 9)];
}
bool Alive(const CEntity* e) { return e && !e->IsDead() && !e->IsMarkedForDes(); }
bool Wasp(EMobType t) { return t == EMobType::Wasp || t == EMobType::HelWasp || t == EMobType::MechaWasp; }
bool MountedShooter(EMobType t) { return Wasp(t) || t==EMobType::Scorpion; }
bool RecoilShooter(EMobType t) { return Wasp(t) || t==EMobType::Mantis; }
float RangedMissileLifetime(EMobType type)
{ return game_config::default_missile_lifetime * (type == EMobType::MechaWasp ? 2.f : 1.f); }
EWaspMissileModel WaspModel(EMobType type)
{ return type==EMobType::Scorpion?EWaspMissileModel::Scorpion:type == EMobType::Wasp ? EWaspMissileModel::Normal : type == EMobType::HelWasp ? EWaspMissileModel::Hel : EWaspMissileModel::Mecha; }
EWaspMissileModel WaspModel(EExpansionMissileKind kind)
{ return kind==EExpansionMissileKind::Scorpion?EWaspMissileModel::Scorpion:kind == EExpansionMissileKind::Wasp ? EWaspMissileModel::Normal : kind == EExpansionMissileKind::HelWasp ? EWaspMissileModel::Hel : EWaspMissileModel::Mecha; }
EExpansionMissileKind WaspKind(EMobType type)
{ return type==EMobType::Scorpion?EExpansionMissileKind::Scorpion:type == EMobType::Wasp ? EExpansionMissileKind::Wasp : type == EMobType::HelWasp ? EExpansionMissileKind::HelWasp : EExpansionMissileKind::MechaWasp; }
bool Stationary(EMobType t)
{
    return t == EMobType::Cactus || t == EMobType::Sponge || t == EMobType::Bush ||
        t == EMobType::Tomb || t == EMobType::FireAntBurrow || t == EMobType::TermiteMound;
}
void PutHandle(CSnapshotWriter& w, const std::string& key, const SEntityHandle& h)
{
    w.Field(key + "_id", h.id); w.UInt64(key + "_gen", h.generation);
    w.Field(key + "_world", h.world_id); w.UInt64(key + "_instance", h.world_instance_generation);
}
SEntityHandle ReadExpansionHandle(const CSnapshotReader& r, const std::string& key)
{
    return {r.Int(key + "_id", -1), r.UInt64(key + "_gen"), r.UInt32(key + "_world"), r.UInt64(key + "_instance")};
}
void PutHandles(CSnapshotWriter& w, const std::string& key, const std::vector<SEntityHandle>& values)
{
    w.Field(key + "_count", static_cast<int>(values.size()));
    for (std::size_t i = 0; i < values.size(); ++i) PutHandle(w, key + std::to_string(i), values[i]);
}
void GetHandles(const CSnapshotReader& r, const std::string& key, std::vector<SEntityHandle>& values)
{
    values.clear();
    for (int i = 0, n = std::clamp(r.Int(key + "_count", 0), 0, 4096); i < n; ++i)
        values.push_back(ReadExpansionHandle(r, key + std::to_string(i)));
}
void SplitCentipede(CMobBase& root, int cut, CEntity* attacker)
{
    auto* chain = dynamic_cast<IMultiSegmentRootMob*>(&root);
    if (!chain || !root.GameWorld() || !IsExpansionCentipede(root.GetMobType())) return;
    const auto refs = chain->GetSegmentReferences();
    CMobBase* promoted = nullptr;
    for (const auto& ref : refs)
        if (ref.index > cut)
            if (auto* body = ResolveMultiSegmentBody(root.GameWorld(), ref.entity_ref); Alive(body)) { promoted = body; break; }
    if (!promoted) return;
    auto replacement = CreateMob(root.GetMobType(), root.GameWorld(), promoted->Pos(), root.NetworkRarity(), false, root.IsNaturallySpawned());
    auto* new_chain = replacement ? dynamic_cast<IMultiSegmentRootMob*>(replacement.get()) : nullptr;
    if (!new_chain) return;
    new_chain->SetSegmentAssemblyState(EMultiSegmentAssemblyState::Complete);
    replacement->RestoreBaseStats(*promoted->GetBaseStats());
    replacement->Health() = promoted->Health(); replacement->Radius() = promoted->Radius();
    replacement->FacingAngle() = promoted->FacingAngle(); replacement->m_vel = promoted->m_vel;
    replacement->SetTeam(root.Team()); replacement->Tags() = root.Tags();
    replacement->GetDamageData() = promoted->GetDamageData();
    auto* new_root = static_cast<CMobBase*>(root.GameWorld()->InsertEntity(std::move(replacement)));
    if (!new_root) return;
    promoted->TransferCombatStatesTo(*new_root);
    int index = 0;
    CMultiSegmentBodyMob<SMobStats>* previous = nullptr;
    for (const auto& ref : refs)
    {
        if (ref.index <= cut) continue;
        chain->DetachSegment(ref.entity_ref, ref.index);
        auto* body = dynamic_cast<CMultiSegmentBodyMob<SMobStats>*>(root.GameWorld()->ResolveEntity(ref.entity_ref));
        if (!body || !Alive(body)) continue;
        if (body == promoted)
        {
            body->SetRootReference({}, -1); body->SetNextSegmentReference({});
            body->MarkForDestroy(EEntityRemovalReason::Transformed);
            continue;
        }
        body->SetRootReference(new_root->GetHandle(), ++index);
        body->SetNextSegmentReference({});
        new_chain->AttachSegment(body->GetHandle(), index);
        if (previous) previous->SetNextSegmentReference(body->GetHandle());
        previous = body;
    }
    for (const auto& ref : chain->GetSegmentReferences())
        if (ref.index == cut - 1)
            if (auto* body = dynamic_cast<IMultiSegmentBodyMob*>(root.GameWorld()->ResolveEntity(ref.entity_ref)))
                body->SetNextSegmentReference({});
    if (attacker && new_root->GetController()) new_root->GetController()->OnDamaged(new_root, attacker);
}
}

bool IsExpansionCentipede(EMobType type)
{
    return type == EMobType::Centipede || type == EMobType::EvilCentipede ||
        type == EMobType::DesertCentipede || type == EMobType::HelCentipede;
}
void SetTermiteMoundEntryCallback(TTermiteMoundEntryCallback callback) { g_mound_entry = callback; }
std::optional<Vec> FindEmergencePosition(CGameWorld& world, Vec center, float radius, float range, EWorldPlane plane)
{
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(radius) ||
        !std::isfinite(range) || radius < 0.f || range < 0.f) return std::nullopt;
    // 在圆内均匀抽样，失败时延迟重试，不能悄悄召唤在主人脚下。
    for (int attempt = 0; attempt < 48; ++attempt)
    {
        const Vec candidate = center + Direction(GetLimitedRng(-pi, pi)) *
            (range * std::sqrt(GetLimitedRng(0.f, 1.f)));
        if (plane == EWorldPlane::Pallid || !world.CircleBlockedByWall(candidate, radius)) return candidate;
    }
    return std::nullopt;
}
void StartSummonEmergence(CMobBase& mob, float seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.f) return;
    mob.m_vel = {};
    mob.AddState(std::make_unique<CSummonEmergenceState>(&mob, seconds, mob.GetRarity()), EStateApplyTiming::DamageProtection);
    mob.BeginPresentation(EEntityAnimation::Burrow, seconds, mob.FacingAngle());
}
void CSummonEmergenceState::Tick(float dt)
{
    if (!std::isfinite(dt) || dt <= 0.f) return;
    if (auto* mob = ResolveOwner())
    {
        mob->m_vel = {};
        if (m_timer > 0.f && m_timer <= dt)
            mob->BeginPresentation(EEntityAnimation::Emerge, .3f, mob->FacingAngle());
    }
    CDiggingState::Tick(dt);
}
CExpansionMissile::CExpansionMissile(CGameWorld* world, Vec pos, float radius, Vec direction,
    float speed, float damage, float health, float lifetime, CEntity* owner, EExpansionMissileKind kind, ERarity rarity)
    : CMissile(world, pos, radius, direction, speed, damage, health, lifetime, owner),
      m_kind(kind), m_direction(Unit(direction)), m_speed(speed)
{
    InitializeRarity(rarity);
    if (kind == EExpansionMissileKind::GhostPetal) m_decay_base_health = 0.f;
    BeginPresentation(EEntityAnimation::Attack, 0.f, Angle(m_direction), static_cast<std::uint8_t>(kind));
}
bool CExpansionMissile::ApplyHit(CEntity* target)
{
    if(m_kind==EExpansionMissileKind::GhostPetal)
        if(const auto* owner=GetOwner())SetTeam(owner->Team());
    if (!Alive(target) || target == GetOwner() || CheckTeam(Team(), target->Team())) return false;
    if (m_kind == EExpansionMissileKind::GhostPetal && !CanPerceiveGhost(target, GetRarity())) return false;
    if (!CMissile::ApplyHit(target)) return false;
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!mob || !Alive(mob)) return true;
    if (m_kind == EExpansionMissileKind::Scorpion)
        mob->AddState(std::make_unique<CPoisonState>(mob, 40.f / 15.f, 15.f * Scale(GetRarity()), GetRarity(), GetOwner()));
    if (m_kind == EExpansionMissileKind::Mantis)
    {
        // 连续命中累加破甲并刷新十秒寿命；沿用统一负甲结算与快照字段。
        mob->AddArmorBreak(4.f * Scale(GetRarity()), 10.f);
        mob->BeginPresentation(EEntityAnimation::Guard, .2f, mob->FacingAngle());
    }
    return true;
}
bool CExpansionMissile::CollidesWithWalls() const
{
    return m_kind != EExpansionMissileKind::Wasp && m_kind != EExpansionMissileKind::Homing &&
        m_kind != EExpansionMissileKind::MechaWasp && m_kind != EExpansionMissileKind::HelWasp &&
        CMissile::CollidesWithWalls();
}
Vec CExpansionMissile::AttachedDirection(const CEntity& owner) const
{
    if (m_kind == EExpansionMissileKind::Scorpion || m_kind == EExpansionMissileKind::Wasp || m_kind == EExpansionMissileKind::MechaWasp || m_kind == EExpansionMissileKind::HelWasp)
    {
        const auto mounts = WaspMissileMounts(WaspModel(m_kind));
        return Direction(owner.FacingAngle() + mounts[std::min<std::size_t>(m_mount_slot, mounts.size()-1)].angle);
    }
    return m_kind == EExpansionMissileKind::Homing ? Direction(owner.FacingAngle() + m_mount_angle) :
        CMissile::AttachedDirection(owner);
}
Vec CExpansionMissile::AttachedPositionOffset(const CEntity& owner) const
{
    if (m_kind != EExpansionMissileKind::Scorpion && m_kind != EExpansionMissileKind::Wasp && m_kind != EExpansionMissileKind::MechaWasp && m_kind != EExpansionMissileKind::HelWasp)
        return CMissile::AttachedPositionOffset(owner);
    const auto mounts = WaspMissileMounts(WaspModel(m_kind));
    const auto& mount = mounts[std::min<std::size_t>(m_mount_slot, mounts.size()-1)];
    const auto forward = Direction(owner.FacingAngle());
    return (forward * mount.forward + Vec{-forward.y, forward.x} * mount.side) * owner.Radius();
}
bool CExpansionMissile::Launch(Vec direction, float speed, float lifetime)
{
    if (!Fire(direction, speed, lifetime)) return false;
    m_direction = Unit(direction); m_speed = speed; m_flight_age = 0.f;
    BeginPresentation(EEntityAnimation::Attack, 0.f, Angle(m_direction), static_cast<std::uint8_t>(m_kind));
    return true;
}
void CExpansionMissile::OnTickMotion(float dt)
{
    if (IsAttachedToOwner()) { CMissile::OnTickMotion(dt); return; }
    m_flight_age += dt;
    if (m_kind == EExpansionMissileKind::TeleportMarker) return;
    CEntity* owner = GetOwner();
    if (m_kind == EExpansionMissileKind::GhostPetal)
    {
        // 仅为旧协议保留枚举；存档恢复时会转换为真实 Basic。
        MarkForDestroy(EEntityRemovalReason::Replaced); return;
    }
    if (m_kind == EExpansionMissileKind::Pearl && m_returning)
    {
        if (!Alive(owner)) { MarkForDestroy(EEntityRemovalReason::OwnerRemoved); return; }
        m_direction = Unit(owner->Pos() - Pos());
        if (DistanceSq(owner->Pos(), Pos()) <= std::pow(owner->Radius() + Radius(), 2.f))
        { MarkForDestroy(EEntityRemovalReason::Consumed); return; }
    }
    if ((m_kind == EExpansionMissileKind::Homing || m_kind == EExpansionMissileKind::MechaWasp) && Alive(owner) && GameWorld())
    {
        const auto perceptible = [&](const CEntity* e) {
            const auto* mob = dynamic_cast<const CMobBase*>(e);
            return !mob || mob->GetMobType() != EMobType::Ghost || CanPerceiveGhost(owner, mob->GetRarity());
        };
        CEntity* target = GameWorld()->ResolveEntity(m_target);
        if (!Alive(target) || CheckTeam(target->Team(), Team()) || !perceptible(target))
        {
            target = nullptr;
            float best = game_config::WorldUnits(1000.f) * game_config::WorldUnits(1000.f);
            GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), std::sqrt(best), [&](CEntity* e) {
                if (!SharesPlane(*e)) return;
                if (!dynamic_cast<CMobBase*>(e) || !Alive(e) || CheckTeam(Team(), e->Team())) return;
                if (!perceptible(e)) return;
                const float distance = DistanceSq(Pos(), e->Pos());
                if (distance < best) { best = distance; target = e; }
            });
            m_target = target ? target->GetHandle() : SEntityHandle{};
        }
        if (Alive(target))
        {
            const float heading = Angle(m_direction);
            const float delta = std::remainder(Angle(target->Pos() - Pos()) - heading, 2.f * pi);
            m_direction = Direction(heading + std::clamp(delta, -2.f * dt, 2.f * dt));
        }
    }
    m_vel = m_direction * m_speed;
    if (m_kind == EExpansionMissileKind::Wasp)
        m_vel += Vec{-m_direction.y, m_direction.x} * (m_speed * .35f * std::sin(m_flight_age * 7.f));
    CMissile::OnTickMotion(dt);
}
void CExpansionMissile::CaptureExpansionSnapshot(CSnapshotWriter& w) const
{
    w.Field("expansion_kind", static_cast<int>(m_kind)); w.Field("expansion_rarity", static_cast<int>(GetRarity()));
    w.Field("expensive", IsExpensive());
    w.Field("flight_direction", m_direction); w.Field("flight_speed", m_speed); w.Field("flight_age", m_flight_age);
    w.Field("returning", m_returning); w.Field("orbit_index", m_orbit_index); PutHandle(w, "flight_target", m_target);
    w.Field("mount_angle", m_mount_angle); w.Field("attached", IsAttachedToOwner());
    w.Field("mount_slot", m_mount_slot);
}
bool CExpansionMissile::RestoreExpansionSnapshot(const CSnapshotReader& r, std::string& error)
{
    const int kind = r.Int("expansion_kind", 0), rarity = r.Int("expansion_rarity", 0);
    if (kind < 0 || kind > static_cast<int>(EExpansionMissileKind::HelWasp) || !IsKnownRarity(static_cast<ERarity>(rarity)))
    { error = "Invalid expansion missile kind/rarity"; return false; }
    m_kind = static_cast<EExpansionMissileKind>(kind); InitializeRarity(static_cast<ERarity>(rarity));
    m_direction = r.Vector2("flight_direction", {1.f, 0.f});
    if (!std::isfinite(m_direction.x) || !std::isfinite(m_direction.y)) m_direction = {1.f, 0.f};
    m_direction = Unit(m_direction); m_speed = Safe(r.Float("flight_speed", 0.f));
    m_flight_age = Safe(r.Float("flight_age", 0.f)); m_returning = r.Bool("returning", false);
    m_orbit_index = std::clamp(r.Int("orbit_index", 0), 0, 14); m_target = ReadExpansionHandle(r, "flight_target");
    const float mount = r.Float("mount_angle", 0.f);
    m_mount_angle = std::isfinite(mount) ? std::remainder(mount, 2.f * pi) : 0.f;
    m_mount_slot = std::clamp(r.Int("mount_slot", 0), 0, m_kind == EExpansionMissileKind::HelWasp ? 4 : 0);
    if (r.Has("attached")) RestoreAttachedToOwner(r.Bool("attached", false));
    return true;
}
void CExpansionMissile::RemapTransferredReferences(TEntityHandleRemap mapping) noexcept
{ CMissile::RemapTransferredReferences(mapping); m_target = RemapTransferredHandle(m_target, mapping); }

CExpansionMob::CExpansionMob(CGameWorld* world, Vec pos, float radius, EMobType type, ERarity rarity, const SMobStats& stats)
    : Base(world, pos, radius, type, rarity, stats)
{
    if (type == EMobType::Shell) m_shield = stats.max_health;
    if (type == EMobType::Garbage) m_spawn_timer = 10.f;
    if (type == EMobType::FireAntBurrow) m_spawn_remaining = 10;
    if (type == EMobType::FireAntBurrow || type == EMobType::TermiteMound)
        // 此状态每帧直接递减计时，因此使用最大有限时长而不是 endless 哨兵。
        AddState(std::make_unique<CInvincibleState>(this, std::numeric_limits<float>::max(), rarity), EStateApplyTiming::DamageProtection);
}
CEntity* CExpansionMob::CombatTarget() const
{
    auto* entity = GameWorld() ? GameWorld()->ResolveEntity(m_target) : nullptr;
    return Alive(entity) && SharesPlane(*entity) ? entity : nullptr;
}
CEntity* CExpansionMob::Home() const
{ auto* e = GameWorld() ? GameWorld()->ResolveEntity(m_home) : nullptr; return Alive(e) ? e : nullptr; }
CEntity* CExpansionMob::Bag() const
{ auto* e = GameWorld() ? GameWorld()->ResolveEntity(m_bag) : nullptr; return Alive(e) ? e : nullptr; }
void CExpansionMob::SetCombatTarget(CEntity* target)
{
    m_target = target && SharesPlane(*target) ? target->GetHandle() : SEntityHandle{};
}
void CExpansionMob::SetAttacking(bool value) { m_attacking = value; }
void CExpansionMob::SetDefending(bool value) { m_defending = value; }

bool CExpansionMob::CanCollide() const
{ return Base::CanCollide() && !m_burrowed && GetMobType() != EMobType::TermiteMound && GetMobType() != EMobType::FireAntBurrow; }
bool CExpansionMob::IsCollisionPositionLocked() const { return Stationary(GetMobType()); }
bool CExpansionMob::CanPhysicallyCollideWith(const CEntity* other) const
{
    if (!other) return false;
    if (GetMobType() == EMobType::Leech)
        if (auto* host = ResolveLeechGrabTarget(); host && (host == other || ShareMultiSegmentAssembly(host, other)))
            return false;
    if (m_home.RefersTo(other->GetHandle())) return false;
    if (const auto* mob = dynamic_cast<const CExpansionMob*>(other))
        if (mob->m_home.RefersTo(GetHandle())) return false;
    return true;
}
bool CExpansionMob::IsFacingLocked() const { return m_phase != 0 || m_recoil_timer>0.f || m_hornet_actions.IsActive(); }
bool CExpansionMob::IsMovementControlledBySkill() const
{ return m_phase != 0 || m_recoil_timer>0.f || m_hornet_actions.IsActive(); }
bool CExpansionMob::IsSkillBusy() const
{ return m_phase != 0 || m_hornet_actions.IsActive() || (GetMobType() == EMobType::Leech && ResolveLeechGrabTarget()); }
std::uint8_t CExpansionMob::GetWindupSkillId() const { return m_phase == 1 ? static_cast<std::uint8_t>(m_ability + 1) : 0; }
int CExpansionMob::GetSkillCount() const
{
    const auto t = GetMobType();
    if (t == EMobType::MechaWasp) return CanUseSkillTier(ERarity::Super) ? 3 : 1;
    if (Wasp(t)) return CanUseSkillTier(ERarity::Eternal) ? 4 :
        CanUseSkillTier(ERarity::Super) ? 3 : 1;
    return t == EMobType::Scorpion || t == EMobType::Mantis || t == EMobType::Shell ||
        t == EMobType::HelBeetle || t == EMobType::HelSpider || t == EMobType::MechaSpider || t == EMobType::Leech ? 1 : 0;
}
bool CExpansionMob::CanCastSkill(int index) const
{
    if (index < 0 || index >= GetSkillCount() || IsSkillBusy() || !GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>()) return false;
    if (index > 0) return m_special_cooldown <= 0.f;
    if (m_cooldown > 0.f || m_missiles_suppressed) return false;
    if(MountedShooter(GetMobType()) && m_mount_reload>0.f) return false;
    if (GetMobType() == EMobType::Scorpion && m_shots > 0 && !CanUseSkillTier(ERarity::Legendary)) return false;
    if ((GetMobType() == EMobType::HelSpider || GetMobType() == EMobType::MechaSpider) &&
        !CanUseSkillTier(ERarity::Super)) return false;
    return true;
}
bool CExpansionMob::TryAttack(CEntity* target)
{
    if (!target) return TryAttackInDirection(Direction(FacingAngle()));
    if (GetMobType() == EMobType::MechaCrab)
    {
        if (!Alive(target) || !SharesPlane(*target) || CheckTeam(Team(), target->Team())) return false;
        SetCombatTarget(target);
        return TryAttackInDirection(target->Pos() - Pos());
    }
    return TryCastSkill(0, target);
}
bool CExpansionMob::TryAttackInDirection(Vec direction)
{
    const float length_squared = LengthSq(direction);
    if (!GameWorld() || IsDead() || IsMarkedForDes() || !std::isfinite(length_squared) || length_squared <= .000001f) return false;
    if (GetMobType() == EMobType::Leech) return TryCastSkill(0, nullptr);
    if (GetMobType() == EMobType::MechaCrab)
    {
        if (HasState<CNullificationState>()) return false;
        m_aim = Unit(direction); m_beam_requested = true;
        if (Presentation().action != EEntityAnimation::Attack)
        {
            BeginPresentation(EEntityAnimation::Attack, .3f, Angle(m_aim)); m_contact_timer = .25f;
        }
        else SetPresentationAimAngle(Angle(m_aim));
        return true;
    }
    return TryCastMissileInDirection(direction);
}
bool CExpansionMob::TryCastSkill(int index, CEntity* target)
{
    if (GetMobType() == EMobType::Leech)
        return CanCastSkill(index) && TryLeechGrab(target);
    if (index == 0 && !target) return TryCastMissileInDirection(Direction(FacingAngle()));
    if (!CanCastSkill(index) || !Alive(target) || !SharesPlane(*target) || CheckTeam(Team(), target->Team())) return false;
    SetCombatTarget(target);
    if (index > 0 && GetMobType() != EMobType::MechaWasp)
    {
        if (!m_hornet_actions.TryStart(this, index, target)) return false;
        m_special_cooldown = 12.f;
        BeginPresentation(EEntityAnimation::Windup, 1.f, Angle(target->Pos() - Pos())); return true;
    }
    m_ability = index; m_aim = Unit(target->Pos() - Pos()); m_teleport_pos = target->Pos();
    if (GetMobType() == EMobType::HelBeetle)
    {
        bool found = false;
        for (int i = 0; i < 12; ++i)
        {
            const Vec candidate = target->Pos() + Direction(i * pi / 6.f) * (Radius() + target->Radius());
            if (GameWorld()->CircleBlockedByWall(candidate, WallCollisionRadius())) continue;
            m_teleport_pos = candidate; found = true; break;
        }
        if (!found) return false;
        auto marker = std::make_unique<CExpansionMissile>(GameWorld(), m_teleport_pos, Radius(), Vec{1.f,0.f},
            0.f, 0.f, 1.f, 1.f, this, EExpansionMissileKind::TeleportMarker, GetRarity());
        GameWorld()->InsertEntity(std::move(marker));
    }
    if (const auto* mob = dynamic_cast<CMobBase*>(target); mob &&
        (GetMobType() == EMobType::Scorpion || CanUseSkillTier(ERarity::Mythic)))
        m_aim = Unit(target->Pos() + mob->m_vel * (Length(target->Pos() - Pos()) / std::max(1.f, game_config::mob_hornet_missile_speed)) - Pos());
    m_phase = 1;
    m_phase_timer = GetMobType() == EMobType::HelBeetle ? 1.f :
        GetMobType() == EMobType::MechaSpider ? 1.5f : GetMobType()==EMobType::HelWasp?.15f:game_config::mob_hornet_attack_windup;
    BeginPresentation(EEntityAnimation::Windup, m_phase_timer, Angle(m_aim), static_cast<std::uint8_t>(index));
    return true;
}
bool CExpansionMob::TryCastMissileInDirection(Vec direction)
{
    if (!(MountedShooter(GetMobType()) || GetMobType() == EMobType::Mantis || GetMobType() == EMobType::Shell)) return false;
    const float length_squared = LengthSq(direction);
    if (!std::isfinite(length_squared) || length_squared <= .000001f) return false;
    if (!CanCastSkill(0)) return false;
    m_aim = Unit(direction); m_ability = 0; m_phase = 1;
    m_phase_timer=GetMobType()==EMobType::HelWasp?.15f:game_config::mob_hornet_attack_windup;
    BeginPresentation(EEntityAnimation::Windup, m_phase_timer, Angle(m_aim)); return true;
}
bool CExpansionMob::RestoreSkillActions(const CSnapshotReader& r, std::uint32_t v, std::string& e)
{ return m_hornet_actions.RestoreSnapshot(r, v, e); }
void CExpansionMob::OnTickBegin(float dt)
{
    if (GetMobType() == EMobType::PharaohBeetle && HasState<CUndeadState>()) m_death_triggered = true;
    Base::OnTickBegin(dt); m_hornet_actions.BeginTick(this, dt);
    m_cooldown = std::max(0.f, m_cooldown - dt); m_special_cooldown = std::max(0.f, m_special_cooldown - dt);
    m_recoil_timer=std::max(0.f,m_recoil_timer-dt);
    expansion_rules::TickNazarDefense(dt, m_nazar_charges, m_guard_timer, m_nazar_reload);
}
void CExpansionMob::CollectTickDependencies(std::vector<SEntityHandle>& output) const
{
    Base::CollectTickDependencies(output);
    if (m_latched.IsValid()) output.push_back(m_latched);
}
void CExpansionMob::OnTickMotion(float dt)
{
    if (m_hornet_actions.TickMotion(this, dt)) { IntegrateMovement(dt); return; }
    if (m_recoil_timer>0.f) { Base::OnTickMotion(dt); return; }
    if (m_phase == 2 && GetMobType() == EMobType::Shell) m_vel = m_aim * GetFinalStats()->max_velocity * 3.f;
    else if (m_phase != 0 || Stationary(GetMobType()) || GetMobType() == EMobType::Garbage) m_vel = {};
    Base::OnTickMotion(dt);
    if (GetMobType() == EMobType::Starfish && LengthSq(m_vel) > .000001f)
        FacingAngle() = Angle(m_vel);
}
void CExpansionMob::OnTickConstraints(float dt)
{
    if (GetMobType() == EMobType::Leech)
    {
        if (auto* target = ResolveLeechGrabTarget()) HoldLeechGrab(*target, dt);
        else ReleaseLeechGrab();
    }
    Base::OnTickConstraints(dt); m_hornet_actions.Constrain(this);
    if (GetMobType() == EMobType::Silverfish)
        if (auto* bag = dynamic_cast<CMobBase*>(Bag()))
        {
            const Vec desired = Pos() + Direction(FacingAngle()) * (Radius() + bag->Radius()) * .9f;
            if (!GameWorld()->SweptCircleBlockedByWall(bag->Pos(), desired, bag->WallCollisionRadius()))
            { bag->Pos() = desired; bag->m_vel = m_vel; bag->SynchronizeEnvironmentAfterDisplacement(); }
        }
}
void CExpansionMob::MoveTowards(const Vec& pos, float dt, float radius) { MoveTowards(pos, dt, radius, 0.f); }
void CExpansionMob::MoveTowards(const Vec& pos, float dt, float radius, float full)
{
    if (Stationary(GetMobType()) || GetMobType() == EMobType::Garbage || IsMovementControlledBySkill()) return;
    if (GetMobType() == EMobType::Fly) { MoveTowardsWithWave(pos, dt, radius, full, m_wave); return; }
    const float previous_angle = FacingAngle();
    Base::MoveTowards(pos, dt, radius, full);
    if (GetMobType() == EMobType::Silverfish && Bag())
    {
        const float turn = std::remainder(FacingAngle() - previous_angle, 2.f * pi);
        FacingAngle() = previous_angle + std::clamp(turn, -2.f * dt, 2.f * dt);
        m_vel = Direction(FacingAngle()) * Length(m_vel);
    }
    if (GetMobType() == EMobType::Roach)
    {
        const float cap = GetFinalStats()->max_velocity * expansion_rules::RoachSpeedFactor(Health(), GetFinalStats()->max_health);
        if (Length(m_vel) > cap) m_vel = Unit(m_vel) * cap;
    }
}
void CExpansionMob::StartDying()
{
    if (m_death_triggered || HasState<CUndeadState>()) return;
    m_death_triggered = true;
    CancelDestroy(); Health() = std::max(1.f, Health());
    const float duration = GetBandageUndeadDuration(GetRarity());
    AddState(std::make_unique<CUndeadState>(this, duration, GetRarity(), -1), EStateApplyTiming::DamageProtection);
    BeginPresentation(EEntityAnimation::DeathLock, duration, FacingAngle());
}
void CExpansionMob::OnTakeDamage(float damage, CEntity* attacker, EDamageType type)
{
    const auto t = GetMobType();
    if (t == EMobType::PharaohBeetle && HasState<CUndeadState>()) m_death_triggered = true;
    if (m_burrowed || t == EMobType::TermiteMound || t == EMobType::FireAntBurrow) return;
    if (t == EMobType::Digger && attacker && CheckTeam(Team(), attacker->Team())) return;
    if (t == EMobType::Fly && BaseDamageType(type) == EDamageType::Normal && CheckChance(.9f)) return;
    if (t == EMobType::NazarBeetle)
    {
        const float duration = NazarBeetleGuardSeconds(GetRarity());
        if (duration > 0.f)
        {
            if (expansion_rules::StartNazarGuard(GetRarity(), m_nazar_charges, m_guard_timer, m_nazar_reload))
            {
                BeginPresentation(EEntityAnimation::Guard, duration, FacingAngle(), static_cast<std::uint8_t>(m_nazar_charges));
            }
            if (m_guard_timer > 0.f) damage *= .02f;
        }
    }
    if (t == EMobType::Shell && m_shield > 0.f)
    {
        const float absorbed = std::min(m_shield, damage); m_shield -= absorbed; damage -= absorbed;
        if (GetController()) GetController()->OnDamaged(this, attacker);
        BeginPresentation(EEntityAnimation::Guard, .15f, FacingAngle());
    }
    Base::OnTakeDamage(damage, attacker, type);
    if (t == EMobType::PharaohBeetle && IsMarkedForDes() && !m_death_triggered && !HasState<CUndeadState>()) StartDying();
    if (IsExpansionCentipede(t) && IsMarkedForDes()) SplitCentipede(*this, 0, attacker);
    if ((t == EMobType::Garbage || t == EMobType::FireAntBurrow) && attacker)
        for (const auto& ref : m_children)
            if (auto* child = dynamic_cast<CMobBase*>(GameWorld()->ResolveEntity(ref)); Alive(child) && child->GetController())
                child->GetController()->OnDamaged(child, attacker);
}
float CExpansionMob::HealAmount(float amount)
{
    if (const auto* anti = FindFirstState<CAntiHealState>()) amount *= std::clamp(anti->GetMedicMultiplier(), 0.f, 1.f);
    const float before = Health(); Health() = std::min(GetFinalStats()->max_health, Health() + std::max(0.f, amount));
    return Health() - before;
}
void CExpansionMob::SetInitialSize(float scale)
{
    Radius() *= scale; m_base_stats.radius = m_final_stats.radius = Radius();
    if (MobSpawnSize(GetMobType()).scales_health)
    { m_base_stats.max_health *= scale; m_final_stats.max_health = m_base_stats.max_health; Health() = m_base_stats.max_health; }
}

float CExpansionMob::AttackFacing() const
{
    const float aim=Angle(m_aim);const auto type=GetMobType();
    if(type==EMobType::HelWasp) return FacingAngle();
    if(type==EMobType::MechaWasp) return aim+(m_shots%2?-1.f:1.f)*3.f*pi/4.f;
    if(MountedShooter(type)) return aim-WaspMissileMounts(WaspModel(type))[0].angle;
    return aim;
}
void CExpansionMob::ApplyShotRecoil(Vec direction)
{
    if(!RecoilShooter(GetMobType())) return;
    m_vel-=Unit(direction)*RangedRecoilSpeed();
    m_recoil_timer=game_config::mob_hornet_attack_recovery;
}
void CExpansionMob::FireVolley(Vec direction, bool radial)
{
    const auto t = GetMobType();
    EExpansionMissileKind kind = EExpansionMissileKind::Plain;
    float damage = 10.f, health = 5.f;
    int count = 1;
    if (t == EMobType::Scorpion) { kind = EExpansionMissileKind::Scorpion; damage = 5.f; }
    if (t == EMobType::Mantis) { kind = EExpansionMissileKind::Mantis; damage = 2.f; health = 2.5f; }
    if (t == EMobType::Wasp) kind = EExpansionMissileKind::Wasp;
    if (t == EMobType::HelWasp) { kind = EExpansionMissileKind::HelWasp; damage = 5.f; health = 2.5f; count = 5; }
    if (t == EMobType::MechaWasp) kind = EExpansionMissileKind::MechaWasp;
    if (t == EMobType::Shell) { kind = EExpansionMissileKind::Pearl; health = 50.f; }
    const ERarity rarity = radial ? LowerRarity(GetRarity(), 1) : GetRarity();
    if (radial) count = 1; // 施法者按顺时针逐发推进，每圈十二个发射方向。
    const float angle = Angle(direction);
    const float lifetime = RangedMissileLifetime(t);
    const float speed = game_config::mob_hornet_missile_speed * (1.f + .1f * GetLevel(rarity)) *
        (t == EMobType::MechaWasp ? .25f : 1.f);
    if (MountedShooter(t) && !radial)
    {
        TickMountedMissiles(0.f);
        FacingAngle()=AttackFacing();HasFacing()=true;
        const auto mounts = WaspMissileMounts(WaspModel(t));
        bool fired=false;
        for (std::size_t slot = 0; slot < mounts.size(); ++slot)
        {
            auto* shot = dynamic_cast<CExpansionMissile*>(GameWorld()->ResolveEntity(m_mounted_missiles[slot]));
            constexpr float hel_spread=2.5f*pi/180.f;
            const float launch_angle=t==EMobType::HelWasp?FacingAngle()+GetLimitedRng(-hel_spread,hel_spread):angle;
            if (Alive(shot)) { shot->RefreshAttachedTransform();
                if(shot->Launch(Direction(launch_angle),speed,lifetime)) {
                    fired=true;m_mounted_missiles[slot]={};
                }
            }
        }
        if(!fired) return;
        ApplyShotRecoil(direction);
        m_mount_reload = t==EMobType::HelWasp?.5f:t==EMobType::Scorpion?5.f:game_config::mob_hornet_missile_reload; ++m_shots;
        RemoveTag(EEntityTag::ClearOwnedEntitiesOnDestroy);
        BeginPresentation(EEntityAnimation::Attack, .2f, angle);
        return;
    }
    for (int i = 0; i < count; ++i)
    {
        const float shot_angle = angle + (radial ? 2.f * pi * i / count : (i - (count - 1) * .5f) * .16f);
        const Vec dir = Direction(shot_angle);
        auto shot = std::make_unique<CExpansionMissile>(GameWorld(), Pos() + dir * Radius(),
            std::max(game_config::WorldUnits(3.f), Radius() * .16f), dir, speed,
            damage * Scale(rarity), health * std::pow(5.f, static_cast<float>(GetLevel(rarity) - 1)),
            t == EMobType::Shell ? 12.f : lifetime, this, kind, rarity);
        if (Wasp(t))
        {
            const auto mounts = WaspMissileMounts(WaspModel(t));
            const int slot = (m_shots + i) % static_cast<int>(mounts.size());
            shot->SetMountSlot(slot); shot->Radius() = Radius() * mounts[slot].radius;
            shot->AttachToOwner(); shot->Launch(dir, speed, lifetime);
        }
        if (auto* entity = GameWorld()->InsertEntity(std::move(shot)); entity && t == EMobType::Shell)
            m_pearls.push_back(entity->GetHandle());
    }
    ++m_shots;
    ApplyShotRecoil(direction);
    // 机械胡蜂死亡后，已发射导弹失去制导并沿当前方向继续飞行。
    if (Wasp(t)) RemoveTag(EEntityTag::ClearOwnedEntitiesOnDestroy);
    BeginPresentation(EEntityAnimation::Attack, .2f, angle);
}
void CExpansionMob::TickMountedMissiles(float dt)
{
    const bool hel = GetMobType() == EMobType::HelWasp;
    if (!MountedShooter(GetMobType()) || !GameWorld() || IsDead() || IsMarkedForDes()) return;
    m_mount_reload = std::max(0.f, m_mount_reload - dt);
    const auto mounts = WaspMissileMounts(WaspModel(GetMobType()));
    // 旧快照曾给机械胡蜂装两枚通用弹；恢复后撤销旧挂载，再按原 SVG 重建。
    for (std::size_t slot = 0; slot < m_mounted_missiles.size(); ++slot)
    {
        auto* shot = dynamic_cast<CExpansionMissile*>(GameWorld()->ResolveEntity(m_mounted_missiles[slot]));
        if (!Alive(shot)) {
            if(m_mounted_missiles[slot].IsValid()) m_mount_reload=std::max(m_mount_reload,hel?.5f:GetMobType()==EMobType::Scorpion?5.f:game_config::mob_hornet_missile_reload);
            m_mounted_missiles[slot] = {}; continue;
        }
        const auto expected = WaspKind(GetMobType());
        if (slot < mounts.size() && shot->GetOwner() == this && shot->IsAttachedToOwner() &&
            shot->Kind() == expected && shot->MountSlot() == static_cast<int>(slot)) continue;
        if (shot->GetOwner() == this && shot->IsAttachedToOwner()) shot->MarkForDestroy(EEntityRemovalReason::Consumed);
        m_mounted_missiles[slot] = {};
    }
    if (m_mount_reload > 0.f || m_missiles_suppressed) return;
    if(GetMobType()==EMobType::Scorpion && m_shots>0 && !CanUseSkillTier(ERarity::Legendary)) return;
    for (std::size_t slot = 0; slot < mounts.size(); ++slot)
    {
        if (Alive(GameWorld()->ResolveEntity(m_mounted_missiles[slot]))) continue;
        auto shot = std::make_unique<CExpansionMissile>(GameWorld(), Pos(),
            Radius() * mounts[slot].radius, Vec{1.f, 0.f}, 0.f,
            (hel || GetMobType()==EMobType::Scorpion ? 5.f : 10.f) * Scale(GetRarity()), (hel ? 2.5f : 5.f) * std::pow(5.f, static_cast<float>(GetLevel(GetRarity()) - 1)),
            RangedMissileLifetime(GetMobType()), this, WaspKind(GetMobType()), GetRarity());
        shot->SetMountSlot(static_cast<int>(slot));
        shot->AttachToOwner();
        if (auto* entity = GameWorld()->InsertEntity(std::move(shot))) m_mounted_missiles[slot] = entity->GetHandle();
    }
    // 挂载弹由宿主清理；已经射出的弹体不随宿主死亡销毁。
    RemoveTag(EEntityTag::ClearOwnedEntitiesOnDestroy);
}
void CExpansionMob::SpawnWeb(float radius)
{
    auto web = std::make_unique<CSpiderWebZone>(GameWorld(), Pos(), radius, this,
        game_config::mob_spider_web_lifetime, game_config::mob_spider_web_speed_multiplier);
    GameWorld()->InsertEntity(std::move(web));
    if (GetMobType() == EMobType::MechaSpider)
        m_electric_webs.push_back({Pos(), radius, game_config::mob_spider_web_lifetime});
}
void CExpansionMob::FinishAbility()
{
    const auto t = GetMobType();
    m_phase = 0;
    if (t == EMobType::HelBeetle)
    {
        const bool moved = !GameWorld()->CircleBlockedByWall(m_teleport_pos, WallCollisionRadius());
        if (moved) { Pos() = PrevPos() = m_teleport_pos; SynchronizeEnvironmentAfterDisplacement(); }
        m_cooldown = 10.f; m_vel = {};
        BeginPresentation(moved ? EEntityAnimation::Teleport : EEntityAnimation::Recover, .3f, Angle(m_aim));
    }
    else if (t == EMobType::Shell)
    {
        if (m_shots < 4)
        {
            FireVolley(m_aim); m_phase = 2; m_phase_timer = .25f;
            BeginPresentation(EEntityAnimation::Attack, .25f, Angle(m_aim));
        }
        else
        {
            for (const auto& ref : m_pearls)
                if (auto* pearl = dynamic_cast<CExpansionMissile*>(GameWorld()->ResolveEntity(ref))) pearl->Recall();
            m_shots = 0; m_phase = 3; m_phase_timer = 1.f;
            BeginPresentation(EEntityAnimation::Recover, 1.f, FacingAngle());
        }
        m_cooldown = .5f; // 加上下一次半秒预瞄，连续冲刺间隔为一秒。
    }
    else if (t == EMobType::HelSpider || t == EMobType::MechaSpider)
    {
        SpawnWeb(std::max(Radius() * 6.f, game_config::WorldUnits(350.f)));
        m_cooldown = 12.f; BeginPresentation(EEntityAnimation::Attack, .4f, FacingAngle());
    }
    else if (t == EMobType::MechaWasp && m_ability == 1)
    {
        m_phase = 4; m_phase_timer = 0.f; m_shots = 0; m_special_cooldown = 15.f;
        BeginPresentation(EEntityAnimation::Attack, 3.f, Angle(m_aim), 1);
    }
    else if (t == EMobType::MechaWasp && m_ability > 1)
    {
        for (int i = 0; i < 4; ++i) SpawnChild(EMobType::MechaWasp, ERarity::Ultra);
        m_special_cooldown = 20.f; BeginPresentation(EEntityAnimation::Summon, .5f, FacingAngle());
    }
    else if (t == EMobType::Mantis)
    {
        FireVolley(m_aim); m_burst_remaining = 2; m_phase = 5;
        m_phase_timer = expansion_rules::mantis_burst_interval;
    }
    else { FireVolley(m_aim); m_cooldown = t==EMobType::Scorpion?5.f:t==EMobType::HelWasp?.5f:game_config::mob_hornet_attack_interval; }
}
CMobBase* CExpansionMob::SpawnChild(EMobType type, ERarity rarity, bool rewards, bool dying)
{
    auto child = dying ? CreateDyingBandageBeetle(*GameWorld(), Pos(), rarity, GetHandle()) :
        CreateMob(type, GameWorld(), Pos(), rarity, false, false);
    if (!child) return nullptr;
    child->SetTeam(type == EMobType::Digger ? 1 : Team());
    if (!rewards) child->AddTag(EEntityTag::NoDefeatRewards);
    bool placed = false;
    if (dying && GetMobType() == EMobType::PharaohBeetle)
    {
        const float tile=GameWorld()->GetMap()?static_cast<float>(GameWorld()->GetMap()->tile_width):game_config::garden_tile_world_size;
        const auto pos = FindEmergencePosition(*GameWorld(), Pos(), child->Radius(), tile, Plane());
        if (!pos) return nullptr;
        child->Pos() = child->PrevPos() = *pos; placed = true;
    }
    for (int i = 0; !placed && i < 12; ++i)
    {
        const Vec pos = Pos() + Direction(GetLimitedRng(-pi, pi)) * (Radius() + child->Radius()) * 1.05f;
        if (Plane() != EWorldPlane::Pallid && GameWorld()->CircleBlockedByWall(pos, child->WallCollisionRadius())) continue;
        child->Pos() = child->PrevPos() = pos; placed = true; break;
    }
    if (!placed && Plane() != EWorldPlane::Pallid && GameWorld()->CircleBlockedByWall(Pos(), child->WallCollisionRadius())) return nullptr;
    child->RestorePlaneState(Plane(), {});
    if (auto* expansion = dynamic_cast<CExpansionMob*>(child.get())) expansion->SetHome(GetHandle());
    if (GetMobType() == EMobType::FireAntBurrow && type == EMobType::SoldierFireAnt)
    {
        auto controller = std::make_unique<CSummonedMeleeController>(GetHandle());
        controller->SetPersistAfterOwnerDeath(true); child->SetController(std::move(controller));
    }
    auto* result = static_cast<CMobBase*>(GameWorld()->InsertEntity(std::move(child)));
    if (result) m_children.push_back(result->GetHandle());
    return result;
}
void CExpansionMob::CreditChildDamage(const CMobBase& child)
{
    if (GetMobType() != EMobType::FireAntBurrow) return;
    for (const auto& credit : child.GetDamageData())
    {
        if (credit.m_total_dmg < child.GetBaseStats()->max_health * .05f) continue;
        const auto grant = [&](CMobBase& recipient) {
            auto& records = recipient.GetDamageData();
            for (const auto& previous : records)
                if (previous.m_account_name == credit.m_account_name && previous.m_inventory_account == credit.m_inventory_account &&
                    previous.m_progress_account == credit.m_progress_account) return;
            auto entry = credit; entry.m_total_dmg = recipient.GetBaseStats()->max_health; entry.ResetTimer(); records.push_back(std::move(entry));
        };
        grant(*this);
        for (const auto& ref : m_children)
            if (auto* digger = dynamic_cast<CMobBase*>(GameWorld()->ResolveEntity(ref)); digger && digger->GetMobType() == EMobType::Digger)
                grant(*digger);
    }
}
void CExpansionMob::TickSummons(float dt)
{
    std::erase_if(m_children, [&](const auto& ref) { return !Alive(GameWorld()->ResolveEntity(ref)); });
    const auto t = GetMobType();
    m_spawn_timer -= dt;
    if (t == EMobType::PharaohBeetle && m_spawn_timer <= 0.f)
    {
        m_spawn_timer = 1.f;
        if (CombatTarget() || HasState<CUndeadState>())
        { SpawnChild(EMobType::BandageBeetle, LowerRarity(GetRarity(), 2), false, true); BeginPresentation(EEntityAnimation::Summon, .2f, FacingAngle()); }
    }
    if (t == EMobType::Garbage && m_spawn_timer <= 0.f)
    {
        const bool boss = CanUseSkillTier(ERarity::Super) && CombatTarget();
        m_spawn_timer = boss ? 1.f : 10.f;
        // 资料未确认首领召唤数量上限，沿用世界实体容量限制。
        if (boss || m_children.size() < 4)
        { SpawnChild(EMobType::Fly, boss ? ERarity::Ultra : GetRarity()); BeginPresentation(EEntityAnimation::Summon, .3f, FacingAngle()); }
    }
    if (t == EMobType::Bush && CanUseSkillTier(ERarity::Super) && CombatTarget() && m_spawn_timer <= 0.f)
    {
        m_spawn_timer = 12.f;
        constexpr EMobType types[]{EMobType::Mantis, EMobType::Leafbug, EMobType::Firefly, EMobType::SoldierTermite};
        for (const auto type : types) SpawnChild(type, ERarity::Ultra);
        BeginPresentation(EEntityAnimation::Summon, .6f, FacingAngle());
    }
    if (t == EMobType::FireAntBurrow)
    {
        if (!m_burrow_activated && CombatTarget())
        {
            m_burrow_activated = true;
            if (CheckChance(.075f)) SpawnChild(EMobType::Digger, GetRarity(), true);
        }
        if (m_burrow_activated && m_spawn_remaining > 0 && m_spawn_timer <= 0.f)
        {
            if (SpawnChild(EMobType::SoldierFireAnt, m_spawn_remaining % 2 ? LowerRarity(GetRarity(), 1) : GetRarity(), true))
                --m_spawn_remaining;
            m_spawn_timer = expansion_rules::fire_burrow_release_interval;
            Radius() = GetBaseStats()->radius * (.35f + .65f * m_spawn_remaining / 10.f);
            BeginPresentation(EEntityAnimation::Summon, .35f, FacingAngle());
        }
        const bool has_soldiers = std::any_of(m_children.begin(), m_children.end(), [&](const auto& ref) {
            const auto* mob = dynamic_cast<const CMobBase*>(GameWorld()->ResolveEntity(ref));
            return Alive(mob) && mob->GetMobType() == EMobType::SoldierFireAnt;
        });
        if (m_burrow_activated && m_spawn_remaining == 0 && !has_soldiers)
        {
            for (auto* state : FindStates<CInvincibleState>()) RemoveState(state, EStateApplyTiming::DamageProtection);
            Health() = 0.f; MarkForDestroy(EEntityRemovalReason::Defeated);
        }
    }
}
void CExpansionMob::TickElectricWebs(float dt)
{
    for (auto& web : m_electric_webs)
    {
        const float elapsed = std::min(dt, web.timer); web.timer -= dt;
        GameWorld()->GetSpatialGrid().ForEachInRange(web.pos, web.radius, [&](CEntity* e) {
            if (!SharesPlane(*e)) return;
            auto* mob = dynamic_cast<CMobBase*>(e);
            if (!Alive(mob) || CheckTeam(Team(), mob->Team()) || DistanceSq(web.pos, mob->Pos()) > std::pow(web.radius + mob->Radius(), 2.f)) return;
            mob->TakeDamage(30.f * Scale(GetRarity()) * elapsed, this, EDamageType::Lighting);
        });
    }
    std::erase_if(m_electric_webs, [](const auto& web) { return web.timer <= 0.f; });
}
void CExpansionMob::TickContacts(float dt)
{
    const auto t = GetMobType();
    if (t == EMobType::MechaCrab)
    {
        CEntity* target = CombatTarget();
        const bool requested = std::exchange(m_beam_requested, false);
        if (!requested || IsDead() || IsMarkedForDes() || HasState<CNullificationState>() ||
            (IsPlayerControlled() ? !m_attacking : (!Alive(target) || CheckTeam(Team(), target->Team()))))
        {
            if (Presentation().action == EEntityAnimation::Attack) BeginPresentation(EEntityAnimation::Recover, .1f, FacingAngle());
            return;
        }
        const Vec beam = !IsPlayerControlled() && target ? Unit(target->Pos() - Pos()) : m_aim;
        SetPresentationAimAngle(Angle(beam));
        const float reach = std::min(GetFinalStats()->horizon, game_config::WorldUnits(650.f));
        GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), reach, [&](CEntity* e) {
            if (!SharesPlane(*e)) return;
            if (!dynamic_cast<CMobBase*>(e) || !Alive(e) || CheckTeam(Team(), e->Team())) return;
            const Vec delta = e->Pos() - Pos(); const float along = delta.x * beam.x + delta.y * beam.y;
            if (along < 0.f || along > reach || std::abs(delta.x * beam.y - delta.y * beam.x) > e->Radius() + game_config::WorldUnits(4.f)) return;
            if (Plane() == EWorldPlane::Pallid || !GameWorld()->SegmentBlockedByWall(Pos(), e->Pos()))
                e->TakeDamage(5.f * Scale(GetRarity()) * dt, this, EDamageType::Lighting);
        });
        if (m_contact_timer <= 0.f) { BeginPresentation(EEntityAnimation::Attack, .3f, Angle(beam)); m_contact_timer = .25f; }
    }
    if ((t == EMobType::HelSpider || t == EMobType::MechaSpider) && m_contact_timer <= 0.f)
    {
        m_contact_timer = .5f;
        GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), Radius() + game_config::WorldUnits(150.f), [&](CEntity* e) {
            if (!SharesPlane(*e)) return;
            auto* mob = dynamic_cast<CMobBase*>(e);
            if (!Alive(mob) || CheckTeam(Team(), mob->Team()) || !IsCollision(*mob)) return;
            if (t == EMobType::HelSpider)
                mob->AddState(std::make_unique<CPoisonState>(mob, 80.f / 30.f, 30.f * Scale(GetRarity()), GetRarity(), this));
            else mob->TakeDamage(30.f * Scale(GetRarity()) * .5f, this, EDamageType::Lighting);
        });
    }
    m_contact_timer -= dt;
}
bool CExpansionMob::IsValidLeechGrabTarget(const CEntity* target) const
{
    const auto* mob = dynamic_cast<const CMobBase*>(target);
    return GameWorld() && Alive(this) && mob && mob != this && SharesPlane(*mob) &&
        Alive(mob) && mob->CanCollide() && !CheckTeam(Team(), mob->Team()) && !ShareMultiSegmentAssembly(this, mob) &&
        !HasState<CNullificationState>() && !HasState<CDiggingState>() &&
        !mob->HasState<CNullificationState>() && !mob->HasState<CDiggingState>() &&
        (Plane() == EWorldPlane::Pallid ||
         !GameWorld()->SweptCircleBlockedByWall(Pos(), mob->Pos(), 0.f, WallCollisionMask()));
}
CMobBase* CExpansionMob::ResolveLeechGrabTarget() const
{
    auto* target = GameWorld() ? GameWorld()->ResolveEntity(m_latched) : nullptr;
    if (!IsValidLeechGrabTarget(target)) return nullptr;
    const float distance = Radius() + target->Radius() + Radius() * expansion_rules::leech_grab_break_radius_multiplier;
    return DistanceSq(Pos(), target->Pos()) <= distance * distance ? static_cast<CMobBase*>(target) : nullptr;
}
bool CExpansionMob::TryLeechGrab(CEntity* preferred)
{
    ReleaseLeechGrab();
    const float reach = Radius() * (1.f + expansion_rules::leech_grab_contact_radius_multiplier);
    const auto in_contact = [&](CEntity* target) {
        return IsValidLeechGrabTarget(target) && DistanceSq(Pos(), target->Pos()) <= std::pow(reach + target->Radius(), 2.f);
    };
    CEntity* selected = in_contact(preferred) ? preferred : nullptr;
    float nearest = std::numeric_limits<float>::max();
    if (!selected) GameWorld()->ForEachEntityInEdgeRange(Pos(), reach, [&](CEntity* candidate) {
        if (!SharesPlane(*candidate)) return;
        if (!in_contact(candidate)) return;
        const float distance = DistanceSq(Pos(), candidate->Pos());
        if (distance < nearest) { selected = candidate; nearest = distance; }
    });
    if (!selected) return false;
    m_latched = selected->GetHandle(); m_drain_timer = LeechDrainInterval(); m_attacking = true;
    m_aim = Unit(selected->Pos() - Pos());
    BeginPresentation(EEntityAnimation::Drain, 0.f, Angle(m_aim));
    return true;
}
void CExpansionMob::HoldLeechGrab(CMobBase& target, float dt)
{
    // 吸附只修正水蛭自身，宿主的位置和速度均由宿主管理。
    m_aim = Unit(target.Pos() - Pos());
    SetPresentationAimAngle(Angle(m_aim));
    if (!std::isfinite(dt) || dt <= 0.f) return;
    const float distance = target.Radius() + Radius() * expansion_rules::leech_cling_surface_radius_scale;
    const Vec desired = target.Pos() - m_aim * distance;
    const float follow = std::clamp(dt * expansion_rules::leech_cling_follow_per_second, 0.f, expansion_rules::leech_cling_max_follow);
    const Vec corrected = Pos() + (desired - Pos()) * follow;
    if (!GameWorld()->SweptCircleBlockedByWall(Pos(), corrected, WallCollisionRadius(), WallCollisionMask()))
    {
        Pos() = corrected;
        SynchronizeEnvironmentAfterDisplacement();
    }
    const float blend = follow * expansion_rules::leech_cling_velocity_blend;
    m_vel = m_vel * (1.f - blend) + target.m_vel * blend;
}
void CExpansionMob::ReleaseLeechGrab()
{
    if (m_latched.IsValid() && Presentation().action == EEntityAnimation::Drain)
        BeginPresentation(EEntityAnimation::Idle, 0.f, FacingAngle());
    m_latched = {}; m_drain_timer = 0.f; m_attacking = false;
}
void CExpansionMob::TickLeech(float dt)
{
    auto* target = ResolveLeechGrabTarget();
    if (!target) { ReleaseLeechGrab(); return; }
    m_attacking = true;
    m_aim = Unit(target->Pos() - Pos());
    SetPresentationAimAngle(Angle(m_aim));
    if (!std::isfinite(dt) || dt <= 0.f) return;
    const float interval = LeechDrainInterval();
    m_drain_timer -= dt;
    // 碰撞伤害按每 tick 的接触次数结算；固定脉冲也保证普通护甲不会随调用步长变化。
    for (int pulse = 0; m_drain_timer <= interval * .0001f && pulse < 256; ++pulse)
    {
        m_drain_timer += interval;
        CMobBase* receiver = target;
        if (const auto* segment = dynamic_cast<const IMultiSegmentBodyMob*>(target); segment && SharesMultiSegmentRootHealth(*target))
            receiver = ResolveMultiSegmentRoot(GameWorld(), segment->RootHandle());
        if (!receiver) { ReleaseLeechGrab(); return; }
        const float before = std::max(0.f, receiver->Health());
        const double raw = static_cast<double>(Safe(GetFinalStats()->damage)) * std::max(1, game_config::entity_mob_mob_hits_per_tick) *
            expansion_rules::leech_drain_contact_fraction;
        target->TakeDamage(static_cast<float>(std::min(raw, static_cast<double>(std::numeric_limits<float>::max()))), this, EDamageType::Normal);
        if (Alive(this)) HealAmount(std::max(0.f, before - std::max(0.f, receiver->Health())));
        if (!ResolveLeechGrabTarget()) { ReleaseLeechGrab(); return; }
    }
}
void CExpansionMob::OnTickActions(float dt)
{
    if (!GameWorld()) return;
    m_hornet_actions.TickActions(this, dt);
    TickMountedMissiles(dt);
    if (m_phase)
    {
        if(m_phase==1 && m_ability==0 && GetMobType()!=EMobType::HelWasp &&
            (MountedShooter(GetMobType()) || GetMobType()==EMobType::Mantis))
            FacingAngle()=TurnRangedFacing(FacingAngle(),AttackFacing(),dt,game_config::mob_hornet_attack_windup);
        m_phase_timer -= dt;
        // 保留帧内余量，大步长也必须按时序完整发射而不是吞掉后续豆子。
        for (int step = 0; m_phase && m_phase_timer <= 0.f && step < 40; ++step)
        {
            if (m_phase == 4)
            {
                FireVolley(Direction(Angle(m_aim) + m_shots * pi / 6.f), true); m_phase_timer += 1.f / 12.f;
                if (m_shots >= 36) { m_phase = 0; m_cooldown = 2.f; }
            }
            else if (m_phase == 5)
            {
                if (m_burst_remaining > 0) { FireVolley(m_aim); --m_burst_remaining; }
                m_phase_timer += expansion_rules::mantis_burst_interval;
                if (m_burst_remaining == 0) { m_phase = 0; m_cooldown = 3.f; }
            }
            else if (m_phase == 1)
            {
                const float overshoot = -m_phase_timer;
                FinishAbility();
                if (m_phase) m_phase_timer -= overshoot;
            }
            else { m_phase = 0; BeginPresentation(EEntityAnimation::Recover, .3f, FacingAngle()); }
        }
    }
    const auto t = GetMobType();
    if (t == EMobType::DesertCentipede)
    {
        m_burrow_timer -= dt;
        if (m_burrow_timer <= 0.f)
        { m_burrowed = !m_burrowed; m_burrow_timer = m_burrowed ? 3.f : 6.f;
          BeginPresentation(m_burrowed ? EEntityAnimation::Burrow : EEntityAnimation::Emerge, m_burrowed ? 3.f : .5f, FacingAngle()); }
    }
    if (t == EMobType::Square) { m_wave += dt; FacingAngle() = std::remainder(m_wave * .2f, 2.f * pi); }
    if (t == EMobType::Shell && !CombatTarget()) m_shield = std::min(GetFinalStats()->max_health, m_shield + GetFinalStats()->max_health * .1f * dt);
    if (t == EMobType::Starfish)
    {
        if (Health() < GetFinalStats()->max_health * .5f && !m_healing)
        { m_healing = true; BeginPresentation(EEntityAnimation::Recover, 0.f, FacingAngle()); }
        if (m_healing)
        {
            HealAmount(GetFinalStats()->max_health * .1f * dt);
            if (Health() >= GetFinalStats()->max_health)
            { m_healing = false; BeginPresentation(EEntityAnimation::Idle, 0.f, FacingAngle()); }
        }
    }
    if (t == EMobType::Digger)
    { Health() -= GetFinalStats()->max_health * dt / 120.f; if (Health() <= 0.f) MarkForDestroy(EEntityRemovalReason::Defeated); }
    if (t == EMobType::Leech) TickLeech(dt);
    if ((t == EMobType::HelSpider || t == EMobType::MechaSpider) && CombatTarget() &&
        CanUseSkillTier(ERarity::Legendary))
    {
        m_burrow_timer -= dt;
        if (m_burrow_timer <= 0.f) { m_burrow_timer = std::max(.1f, game_config::mob_spider_web_interval); SpawnWeb(Radius()); }
    }
    TickSummons(dt); TickElectricWebs(dt); TickContacts(dt);
    if (t == EMobType::TermiteMound && (m_entry_timer -= dt) <= 0.f)
    {
        m_entry_timer = 1.f;
        GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), Radius() + game_config::default_flower_radius, [&](CEntity* entity) {
            if (!SharesPlane(*entity)) return;
            auto* entrant = dynamic_cast<CPlayerFlower*>(entity);
            if (!Alive(entrant) || !IsCollision(*entrant)) return;
            bool entered = false;
            if (g_mound_entry) entered = g_mound_entry(*this, *entrant);
            else if (GameContext())
                if (auto* player = GameContext()->FindPlayerFromEntity(entrant))
                    entered = GameContext()->Worlds().EnterMountedWorld(*player, GetHandle());
            if (entered) BeginPresentation(EEntityAnimation::Teleport, .5f, FacingAngle());
        });
    }
}

void CExpansionMob::OnMountedWorldClosed(const std::vector<SPlayerSessionRef>& participants, bool completed)
{
    if (GetMobType() != EMobType::TermiteMound || m_death_triggered || IsMarkedForDes()) return;
    m_death_triggered = true;
    for (auto* state : FindStates<CInvincibleState>()) RemoveState(state, EStateApplyTiming::DamageProtection);
    if (completed && GameContext())
    {
        for (const auto& reference : participants)
            for (const auto& player : GameContext()->Players())
            {
                if (!player || !player->MatchesSession(reference)) continue;
                CDamageData credit;
                credit.m_account_name = player->GetAccountName(); credit.m_progress_account = player->GetProgressAccountName();
                credit.m_inventory_account = player->GetInventoryAccountName();
                credit.m_total_dmg = GetBaseStats()->max_health; credit.ResetTimer(); GetDamageData().push_back(std::move(credit));
            }
        Health() = 0.f; MarkForDestroy(EEntityRemovalReason::Defeated);
    }
    else MarkForDestroy(EEntityRemovalReason::Expired);
}
void CExpansionMob::OnBeforeRemoved(EEntityRemovalReason reason)
{
    if (GameWorld()) for (auto& handle : m_mounted_missiles)
    {
        if (auto* shot = GameWorld()->ResolveEntity(handle)) shot->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
        handle = {};
    }
    if (reason == EEntityRemovalReason::Defeated && IsExpansionCentipede(GetMobType())) SplitCentipede(*this, 0, nullptr);
    if (reason == EEntityRemovalReason::Defeated && !m_death_triggered)
    {
        m_death_triggered = true;
        if (GetMobType() == EMobType::Tomb && CheckChance(.1f)) SpawnChild(EMobType::BandageBeetle, GetRarity(), true);
        if (GetMobType() == EMobType::Garbage && CheckChance(.1f)) SpawnChild(EMobType::Fly, GetRarity(), true);
    }
    m_hornet_actions.Cancel(this); Base::OnBeforeRemoved(reason);
}
void CExpansionMob::OnWorldTransferCommitted()
{
    if (GetMobType() == EMobType::Leech) ReleaseLeechGrab();
    m_hornet_actions.Cancel(this); m_target = {}; m_latched = {}; m_bag = {}; m_phase = 0;
    m_burst_remaining = 0; m_beam_requested = false; m_electric_webs.clear();
    if (GetMobType() == EMobType::MechaCrab) BeginPresentation(EEntityAnimation::Idle, 0.f, FacingAngle());
}
void CExpansionMob::CollectTransferDependencies(std::vector<SEntityHandle>& output) const
{
    Base::CollectTransferDependencies(output);
    for (const auto& handle : m_mounted_missiles) if (handle.IsValid()) output.push_back(handle);
}
void CExpansionMob::RemapTransferredReferences(TEntityHandleRemap map) noexcept
{
    Base::RemapTransferredReferences(map);
    for (auto* h : {&m_target, &m_home, &m_latched, &m_bag}) *h = RemapTransferredHandle(*h, map);
    for (auto* list : {&m_children, &m_pearls}) for (auto& h : *list) h = RemapTransferredHandle(h, map);
    for (auto& h : m_mounted_missiles) h = RemapTransferredHandle(h, map);
}
void CExpansionBodyMob::OnTakeDamage(float damage, CEntity* attacker, EDamageType type)
{
    auto* root = ResolveRoot();
    if (auto* expanded = dynamic_cast<CExpansionMob*>(root); expanded && expanded->IsBurrowed()) return;
    CMultiSegmentBodyMob::OnTakeDamage(damage, attacker, type);
    if (root && !SharesMultiSegmentRootHealth(*this))
    {
        // 攻击尾节不会激怒整条中立蜈蚣，攻击头部或中间体节会传播仇恨。
        if (NextSegmentHandle().IsValid() && root->GetController()) root->GetController()->OnDamaged(root, attacker);
        if (IsMarkedForDes()) SplitCentipede(*root, SegmentIndex(), attacker);
    }
}
bool CExpansionBodyMob::CanCollide() const
{
    const auto* root = dynamic_cast<const CExpansionMob*>(ResolveRoot());
    return CMultiSegmentBodyMob::CanCollide() && !(root && root->IsBurrowed());
}
bool CExpansionBodyMob::CanPhysicallyCollideWith(const CEntity* other) const
{
    const auto* root = dynamic_cast<const CExpansionMob*>(ResolveRoot());
    if (root && root->GetMobType() == EMobType::Leech) return root->CanPhysicallyCollideWith(other);
    return CMultiSegmentBodyMob::CanPhysicallyCollideWith(other);
}
void CExpansionBodyMob::OnTickActions(float)
{
    if (auto* root = dynamic_cast<CExpansionMob*>(ResolveRoot()))
    {
        if (root->IsBurrowed() && Presentation().action != EEntityAnimation::Burrow)
            BeginPresentation(EEntityAnimation::Burrow, 0.f, FacingAngle());
        else if (!root->IsBurrowed() && Presentation().action == EEntityAnimation::Burrow)
            BeginPresentation(EEntityAnimation::Emerge, .5f, FacingAngle());
        if (SharesMultiSegmentRootHealth(*this)) Health() = root->Health();
    }
}
void CExpansionBodyMob::OnBeforeRemoved(EEntityRemovalReason reason)
{
    if (reason == EEntityRemovalReason::Defeated)
        if (auto* root = ResolveRoot(); root && !SharesMultiSegmentRootHealth(*this))
            SplitCentipede(*root, SegmentIndex(), nullptr);
    CMultiSegmentBodyMob::OnBeforeRemoved(reason);
}

std::unique_ptr<CMobBase> CreateDyingBandageBeetle(CGameWorld& world, Vec pos, ERarity rarity, const SEntityHandle& owner, bool summoned)
{
    auto mob = CreateMob(summoned ? EMobType::SummonedMummy : EMobType::BandageBeetle, &world, pos, rarity, false, false);
    if (!mob) return {};
    if (auto* entity = world.ResolveEntity(owner)) mob->SetTeam(entity->Team());
    mob->Health() = 1.f;
    mob->AddTag(EEntityTag::NoDefeatRewards);
    const float duration = GetBandageUndeadDuration(rarity);
    mob->AddState(std::make_unique<CUndeadState>(mob.get(), duration, rarity, -1), EStateApplyTiming::DamageProtection);
    mob->BeginPresentation(EEntityAnimation::DeathLock, duration, mob->FacingAngle());
    if (owner.IsValid())
    {
        auto controller = std::make_unique<CSummonedMeleeController>(owner);
        controller->SetPersistAfterOwnerDeath(true);
        // 花瓣召唤出的甲虫不受玩家距离约束。
        controller->SetLeashEnabled(!summoned);
        mob->SetController(std::move(controller));
    }
    StartSummonEmergence(*mob);
    return mob;
}

void CExpansionMob::CaptureRuntimeSnapshot(CSnapshotWriter& w) const
{
    w.Field("attacking", m_attacking);
    w.Field("defending", m_defending);
    w.Field("healing", m_healing);
    w.Field("burrowed", m_burrowed);
    w.Field("death_triggered", m_death_triggered);
    w.Field("missiles_suppressed", m_missiles_suppressed);
    w.Field("burrow_activated", m_burrow_activated);
    w.Field("phase", m_phase);
    w.Field("ability", m_ability);
    w.Field("shots", m_shots);
    w.Field("burst_remaining", m_burst_remaining);
    w.Field("mount_reload", m_mount_reload);
    w.Field("recoil_timer",m_recoil_timer);
    for (std::size_t slot = 0; slot < m_mounted_missiles.size(); ++slot) PutHandle(w, "mounted_missile" + std::to_string(slot), m_mounted_missiles[slot]);
    w.Field("spawn_remaining", m_spawn_remaining);
    w.Field("nazar_charges", m_nazar_charges);
    w.Field("phase_timer", m_phase_timer);
    w.Field("cooldown", m_cooldown);
    w.Field("special_cooldown", m_special_cooldown);
    w.Field("spawn_timer", m_spawn_timer);
    w.Field("contact_timer", m_contact_timer);
    w.Field("burrow_timer", m_burrow_timer);
    w.Field("guard_timer", m_guard_timer);
    w.Field("nazar_reload", m_nazar_reload);
    w.Field("shield", m_shield);
    w.Field("wave", m_wave);
    w.Field("drain_timer", m_drain_timer);
    w.Field("entry_timer", m_entry_timer);
    w.Field("aim", m_aim); w.Field("teleport_pos", m_teleport_pos);
    PutHandle(w, "target", m_target);
    PutHandle(w, "home", m_home);
    PutHandle(w, "latched", m_latched);
    PutHandle(w, "bag", m_bag);
    PutHandles(w, "children", m_children); PutHandles(w, "pearls", m_pearls);
    w.Field("electric_web_count", static_cast<int>(m_electric_webs.size()));
    for (std::size_t i = 0; i < m_electric_webs.size(); ++i)
    {
        const auto key = "electric_web" + std::to_string(i); const auto& web = m_electric_webs[i];
        w.Field(key + "_pos", web.pos); w.Field(key + "_radius", web.radius); w.Field(key + "_timer", web.timer);
    }
    CJsonOwner actions = MakeJsonObject(); CSnapshotWriter action_writer(actions.get());
    m_hornet_actions.CaptureSnapshot(action_writer); w.Node("hornet_actions", actions.release());
}
bool CExpansionMob::RestoreRuntimeSnapshot(const CSnapshotReader& r, std::uint32_t version, std::string& error)
{
    if (!Base::RestoreRuntimeSnapshot(r, version, error)) return false;
    m_attacking = r.Bool("attacking", m_attacking);
    m_defending = r.Bool("defending", m_defending);
    m_healing = r.Bool("healing", m_healing);
    m_burrowed = r.Bool("burrowed", m_burrowed);
    m_death_triggered = r.Bool("death_triggered", m_death_triggered);
    m_missiles_suppressed = r.Bool("missiles_suppressed", m_missiles_suppressed);
    m_burrow_activated = r.Bool("burrow_activated", m_burrow_activated);
    m_phase = std::clamp(r.Int("phase", m_phase), 0, 5);
    m_ability = std::clamp(r.Int("ability", m_ability), 0, 3);
    m_shots = std::clamp(r.Int("shots", m_shots), 0, 10000);
    m_burst_remaining = std::clamp(r.Int("burst_remaining", m_burst_remaining), 0, 2);
    m_mount_reload = Safe(r.Float("mount_reload", m_mount_reload));
    m_recoil_timer=Safe(r.Float("recoil_timer",0.f));
    // 单帧攻击请求不跨恢复边界，恢复后由控制器重新提交。
    m_beam_requested = false;
    for (std::size_t slot = 0; slot < m_mounted_missiles.size(); ++slot) m_mounted_missiles[slot] = ReadExpansionHandle(r, "mounted_missile" + std::to_string(slot));
    m_spawn_remaining = std::clamp(r.Int("spawn_remaining", m_spawn_remaining), 0, 10000);
    m_nazar_charges = std::clamp(r.Int("nazar_charges", m_nazar_charges), 0, 3);
    m_phase_timer = Safe(r.Float("phase_timer", m_phase_timer));
    m_cooldown = Safe(r.Float("cooldown", m_cooldown));
    m_special_cooldown = Safe(r.Float("special_cooldown", m_special_cooldown));
    m_spawn_timer = Safe(r.Float("spawn_timer", m_spawn_timer));
    m_contact_timer = Safe(r.Float("contact_timer", m_contact_timer));
    m_burrow_timer = Safe(r.Float("burrow_timer", m_burrow_timer));
    m_guard_timer = Safe(r.Float("guard_timer", m_guard_timer));
    m_nazar_reload = Safe(r.Float("nazar_reload", m_nazar_reload));
    m_shield = Safe(r.Float("shield", m_shield));
    m_wave = Safe(r.Float("wave", m_wave));
    m_drain_timer = Safe(r.Float("drain_timer", m_drain_timer));
    m_entry_timer = Safe(r.Float("entry_timer", m_entry_timer));
    m_aim = r.Vector2("aim", {1.f, 0.f}); m_teleport_pos = r.Vector2("teleport_pos", Pos());
    if (!std::isfinite(m_aim.x) || !std::isfinite(m_aim.y) || !std::isfinite(m_teleport_pos.x) || !std::isfinite(m_teleport_pos.y))
    { error = "Invalid expansion ability coordinates"; return false; }
    m_aim = Unit(m_aim);
    m_target = ReadExpansionHandle(r, "target");
    m_home = ReadExpansionHandle(r, "home");
    m_latched = ReadExpansionHandle(r, "latched");
    if (GetMobType() == EMobType::Leech) m_drain_timer = std::min(m_drain_timer, LeechDrainInterval());
    m_bag = ReadExpansionHandle(r, "bag");
    GetHandles(r, "children", m_children); GetHandles(r, "pearls", m_pearls);
    m_electric_webs.clear();
    for (int i = 0, count = std::clamp(r.Int("electric_web_count", 0), 0, 4096); i < count; ++i)
    {
        const auto key = "electric_web" + std::to_string(i);
        const auto pos = r.Vector2(key + "_pos", Pos());
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) continue;
        m_electric_webs.push_back({pos, Safe(r.Float(key + "_radius", 0.f)), Safe(r.Float(key + "_timer", 0.f))});
    }
    if (r.Has("hornet_actions") && !m_hornet_actions.RestoreSnapshot(CSnapshotReader(r.Node("hornet_actions")), 1, error)) return false;
    if (NazarBeetleGuardSeconds(GetRarity()) <= 0.f) m_guard_timer = 0.f;
    return true;
}

namespace
{
// 数值来自 2026-11-10 的本地卡片存档；缺失的 Eternal 使用 Unique 同档卡片。
// Primordial 沿用现有服务器倍率外推，Expensive 保留 Common 基础属性。
struct SExpansionCard { EMobType type; std::array<float,9> health, damage, armor; };
const SExpansionCard expansion_cards[]{
    {EMobType::Cactus, {35.f, 131.2f, 472.5f, 1890.f, 11340.f, 110565.f, 6889050.f, 153090000.f, 918540032.f}, {35.f, 105.f, 315.f, 945.f, 2835.f, 8505.f, 25515.f, 76545.f, 229635.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Centipede, {25.f, 93.8f, 337.5f, 1350.f, 8100.f, 78975.f, 4920750.f, 109350000.f, 656099968.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::EvilCentipede, {25.f, 93.8f, 337.5f, 1350.f, 8100.f, 78975.f, 4920750.f, 109350000.f, 656099968.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::DesertCentipede, {25.f, 93.8f, 337.5f, 1350.f, 8100.f, 78975.f, 4920750.f, 109350000.f, 656099968.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Square, {35.f, 131.2f, 472.5f, 1890.f, 11340.f, 110565.f, 6889050.f, 153090000.f, 918540032.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::DarkLadybug, {85.f, 318.8f, 1147.5f, 4590.f, 27540.f, 268515.f, 16730550.f, 371790016.f, 2.23073997e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::YellowLadybug, {85.f, 318.8f, 1147.5f, 4590.f, 27540.f, 268515.f, 16730550.f, 371790016.f, 2.23073997e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Scorpion, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {15.f, 45.f, 135.f, 405.f, 1215.f, 3645.f, 10935.f, 32805.f, 98415.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::FireAntBurrow, {100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f}, {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f}},
    {EMobType::Shell, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Starfish, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {20.f, 60.f, 180.f, 540.f, 1620.f, 4860.f, 14580.f, 43740.f, 131220.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Digger, {350.f, 1312.f, 4725.f, 18900.f, 113400.f, 1105650.f, 68890496.f, 1.53089997e+09f, 9.18539981e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Sponge, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Leech, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Fly, {5.f, 18.8f, 67.5f, 270.f, 1620.f, 15795.f, 984150.f, 21870000.f, 131220000.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Leafbug, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {11.f, 32.f, 97.f, 292.f, 875.f, 2624.f, 7873.f, 22453.f, 66193.f}},
    {EMobType::Mantis, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {20.f, 60.f, 180.f, 540.f, 1620.f, 4860.f, 14580.f, 43740.f, 131220.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::TermiteMound, {100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f, 100.f}, {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f}},
    {EMobType::Bush, {25.f, 93.8f, 337.5f, 1350.f, 8100.f, 78975.f, 4920750.f, 109350000.f, 656099968.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Roach, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {20.f, 60.f, 180.f, 540.f, 1620.f, 4860.f, 14580.f, 43740.f, 131220.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Moth, {15.f, 56.2f, 202.5f, 810.f, 4860.f, 47385.f, 2952450.f, 65610000.f, 393660000.f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::HelBeetle, {150.f, 562.5f, 2025.f, 8100.f, 48600.f, 473850.f, 29524500.f, 656099968.f, 3.93660006e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Wasp, {60.f, 225.f, 810.f, 3240.f, 19440.f, 189540.f, 11809800.f, 262440000.f, 1.57464e+09f}, {50.f, 150.f, 450.f, 1350.f, 4050.f, 12150.f, 36450.f, 109350.f, 328050.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::HelSpider, {150.f, 562.5f, 2025.f, 8100.f, 48600.f, 473850.f, 29524500.f, 656099968.f, 3.93660006e+09f}, {15.f, 45.f, 135.f, 405.f, 1215.f, 3645.f, 10935.f, 32805.f, 98415.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::HelCentipede, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::HelWasp, {60.f, 225.f, 810.f, 3240.f, 19440.f, 189540.f, 11809800.f, 262440000.f, 1.57464e+09f}, {50.f, 150.f, 450.f, 1350.f, 4050.f, 12150.f, 36450.f, 109350.f, 328050.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::NazarBeetle, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::MechaWasp, {60.f, 225.f, 810.f, 3240.f, 19440.f, 189540.f, 11809800.f, 262440000.f, 1.57464e+09f}, {50.f, 150.f, 450.f, 1350.f, 4050.f, 12150.f, 36450.f, 109350.f, 328050.f}, {3.f, 8.f, 25.f, 76.f, 227.f, 680.f, 2041.f, 4957.f, 13705.f}},
    {EMobType::MechaSpider, {60.f, 225.f, 810.f, 3240.f, 19440.f, 189540.f, 11809800.f, 262440000.f, 1.57464e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {3.f, 8.f, 25.f, 76.f, 227.f, 680.f, 2041.f, 4957.f, 13705.f}},
    {EMobType::GoldenLeafbug, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {11.f, 32.f, 97.f, 292.f, 875.f, 2624.f, 7873.f, 22453.f, 66193.f}},
    {EMobType::MechaCrab, {75.f, 281.2f, 1012.5f, 4050.f, 24300.f, 236925.f, 14762250.f, 328049984.f, 1.96830003e+09f}, {5.f, 15.f, 45.f, 135.f, 405.f, 1215.f, 3645.f, 10935.f, 32805.f}, {3.f, 8.f, 25.f, 76.f, 227.f, 680.f, 2041.f, 4957.f, 13705.f}},
    {EMobType::PharaohBeetle, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Tomb, {150.f, 562.5f, 2025.f, 8100.f, 48600.f, 473850.f, 29524500.f, 656099968.f, 3.93660006e+09f}, {3.f, 9.f, 27.f, 81.f, 243.f, 729.f, 2187.f, 6561.f, 19683.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Silverfish, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f, 196830.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Garbage, {250.f, 937.5f, 3375.f, 13500.f, 81000.f, 789750.f, 49207500.f, 1.09350003e+09f, 6.56099994e+09f}, {3.f, 9.f, 27.f, 81.f, 243.f, 729.f, 2187.f, 6561.f, 19683.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::DiverAnt, {100.f, 375.f, 1350.f, 5400.f, 32400.f, 315900.f, 19683000.f, 437400000.f, 2.62439987e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
    {EMobType::Ghost, {50.f, 187.5f, 675.f, 2700.f, 16200.f, 157950.f, 9841500.f, 218700000.f, 1.31219994e+09f}, {10.f, 30.f, 90.f, 270.f, 810.f, 2430.f, 7290.f, 21870.f, 65610.f}, {1.f, 2.f, 7.f, 22.f, 65.f, 194.f, 583.f, 583.f, 583.f}},
};
SMobStats ExpansionStats(EMobType type, ERarity rarity)
{
    SMobStats stats;
    const int level = GetLevel(rarity), index = std::clamp(level - 1, 0, 8);
    for (const auto& card : expansion_cards) if (card.type == type)
    {
        stats.max_health = card.health[index]; stats.damage = card.damage[index]; stats.armor = card.armor[index];
        if (level > 9)
        {
            stats.max_health *= game_config::GetMobHealthScaleForLevel(level) / game_config::GetMobHealthScaleForLevel(9);
            stats.damage *= std::pow(3.f, static_cast<float>(level - 9));
        }
        break;
    }
    stats.radius = game_config::mob_beetle_radius * game_config::GetMobRadiusScaleForLevel(level);
    if(type==EMobType::Leech) stats.radius*=.25f;
    if(type==EMobType::Digger) stats.radius*=30.917f/40.834f;
    stats.mass = game_config::mob_beetle_mass * game_config::GetMobMassScaleForLevel(level);
    stats.horizon = game_config::default_horizon * std::pow(static_cast<float>(level), game_config::mob_horizon_scale_exp);
    stats.max_velocity = game_config::default_max_velocity;
    stats.acceleration = game_config::default_acceleration * game_config::mob_acceleration_multiplier;
    if (Stationary(type) || type == EMobType::Garbage) { stats.max_velocity = 0.f; stats.acceleration = 0.f; }
    if (type == EMobType::Roach)
    {
        // 始终取同品质兵蚁原型，不能在蟑螂旧倍率上再次相乘。
        if (const auto* soldier = FindMobPrototype(EMobType::SoldierAnt))
        {
            const auto baseline = soldier->BuildStats(rarity);
            stats.max_velocity = baseline.max_velocity * 2.5f;
            stats.acceleration = baseline.acceleration * .75f;
        }
    }
    if (type == EMobType::DesertCentipede) stats.max_velocity *= 2.5f;
    if (type == EMobType::Leech) stats.max_velocity *= 3.f;
    if (type == EMobType::Fly) stats.max_velocity *= 1.3f;
    if (type == EMobType::Square) stats.max_velocity *= .2f;
    if (type == EMobType::HelCentipede) stats.max_velocity *= 1.2f;
    if (type == EMobType::HelSpider || type == EMobType::MechaSpider) stats.max_velocity = game_config::mob_spider_max_velocity * 1.2f;
    if (type == EMobType::HelBeetle || type == EMobType::PharaohBeetle)
        if(const auto* beetle=FindMobPrototype(EMobType::Beetle)) {
            // 本工厂外层还会统一施加质量倍率，借用参考原型的倍率前属性。
            const auto baseline=beetle->m_stats_factory?beetle->m_stats_factory(rarity):beetle->m_base_stats;
            stats.radius=baseline.radius;stats.mass=baseline.mass;stats.max_velocity=baseline.max_velocity;
            stats.acceleration=baseline.acceleration;stats.turn_speed=baseline.turn_speed;
        }
    if (Wasp(type) || type == EMobType::Scorpion || type == EMobType::Mantis)
        if(const auto* hornet=FindMobPrototype(EMobType::Hornet)) {
            const auto baseline=hornet->m_stats_factory?hornet->m_stats_factory(rarity):hornet->m_base_stats;
            stats.radius=baseline.radius;stats.mass=baseline.mass;
        }
    if (type == EMobType::Digger || type == EMobType::Ghost) stats.max_velocity *= .6f;
    // 电伤与幽灵花瓣独立结算，避免通用碰撞路径重复施加普通伤害。
    if (type == EMobType::MechaCrab || type == EMobType::MechaSpider || type == EMobType::Ghost) stats.damage = 0.f;
    if (type == EMobType::Garbage || type == EMobType::FireAntBurrow || type == EMobType::TermiteMound) stats.radius *= 2.f;
    return stats;
}
template<EMobType Type> bool RegisterExpansion()
{
    CMobPrototype proto;
    proto.m_base_stats = ExpansionStats(Type, ERarity::Common);
    proto.m_stats_factory = [](ERarity rarity) { return ExpansionStats(Type, rarity); };
    proto.m_controller_factory = [](ERarity) { return std::make_unique<CExpansionController>(); };
    proto.m_team = Type == EMobType::Digger ? 1 : 2;
    if (IsExpansionCentipede(Type) || Type == EMobType::Leech)
    {
        proto.m_segment_count_factory = [](ERarity) { return Type == EMobType::Leech ? 9 : (CheckChance(.001f) ? 49 : 9); };
        proto.m_segment_type_factory = [](int) {
            if constexpr(Type == EMobType::Centipede) return ToMobType(EModMobType::CentipedeBody);
            if constexpr(Type == EMobType::EvilCentipede) return ToMobType(EModMobType::EvilCentipedeBody);
            if constexpr(Type == EMobType::DesertCentipede) return ToMobType(EModMobType::DesertCentipedeBody);
            if constexpr(Type == EMobType::HelCentipede) return ToMobType(EModMobType::HelCentipedeBody);
            return ToMobType(EModMobType::LeechBody);
        };
        proto.m_constrain_segment_chain = true; proto.m_share_segment_health = Type == EMobType::Leech;
        proto.m_segment_center_distance_radius_scale = 1.7f;
        proto.m_segment_max_turn_radians = Type == EMobType::Leech ? pi : .8f;
        proto.m_segment_visual_variant_factory = [](int index, int count) -> std::uint8_t { return index == count ? 7 : 1; };
    }
    proto.m_after_create = [](CMobBase& mob, ERarity) {
        constexpr auto size = MobSpawnSize(Type);
        if constexpr(size.minimum != size.maximum) static_cast<CExpansionMob&>(mob).SetInitialSize(GetLimitedRng(size.minimum, size.maximum));
    };
    return RegisterMobPrototype<Type, CExpansionMob>(std::move(proto));
}
template<EModMobType Type, EMobType Head> bool RegisterExpansionBody()
{
    CMobPrototype proto;
    proto.m_stats_factory = [](ERarity rarity) { return ExpansionStats(Head, rarity); };
    proto.m_after_create = [](CMobBase& mob, ERarity) { if constexpr(Head == EMobType::Leech) mob.AddTag(EEntityTag::NoDefeatRewards); };
    return RegisterModMob<Type, CExpansionBodyMob>(std::move(proto), Head);
}
}
bool RegisterExpansionMobs(std::string& error)
{
    bool okay = true;
    okay = RegisterExpansion<EMobType::Cactus>() && okay;
    okay = RegisterExpansion<EMobType::Centipede>() && okay;
    okay = RegisterExpansion<EMobType::EvilCentipede>() && okay;
    okay = RegisterExpansion<EMobType::DesertCentipede>() && okay;
    okay = RegisterExpansion<EMobType::Square>() && okay;
    okay = RegisterExpansion<EMobType::DarkLadybug>() && okay;
    okay = RegisterExpansion<EMobType::YellowLadybug>() && okay;
    okay = RegisterExpansion<EMobType::Scorpion>() && okay;
    okay = RegisterExpansion<EMobType::FireAntBurrow>() && okay;
    okay = RegisterExpansion<EMobType::Shell>() && okay;
    okay = RegisterExpansion<EMobType::Starfish>() && okay;
    okay = RegisterExpansion<EMobType::Digger>() && okay;
    okay = RegisterExpansion<EMobType::Sponge>() && okay;
    okay = RegisterExpansion<EMobType::Leech>() && okay;
    okay = RegisterExpansion<EMobType::Fly>() && okay;
    okay = RegisterExpansion<EMobType::Leafbug>() && okay;
    okay = RegisterExpansion<EMobType::Mantis>() && okay;
    okay = RegisterExpansion<EMobType::TermiteMound>() && okay;
    okay = RegisterExpansion<EMobType::Bush>() && okay;
    okay = RegisterExpansion<EMobType::Roach>() && okay;
    okay = RegisterExpansion<EMobType::Moth>() && okay;
    okay = RegisterExpansion<EMobType::HelBeetle>() && okay;
    okay = RegisterExpansion<EMobType::Wasp>() && okay;
    okay = RegisterExpansion<EMobType::HelSpider>() && okay;
    okay = RegisterExpansion<EMobType::HelCentipede>() && okay;
    okay = RegisterExpansion<EMobType::HelWasp>() && okay;
    okay = RegisterExpansion<EMobType::NazarBeetle>() && okay;
    okay = RegisterExpansion<EMobType::MechaWasp>() && okay;
    okay = RegisterExpansion<EMobType::MechaSpider>() && okay;
    okay = RegisterExpansion<EMobType::GoldenLeafbug>() && okay;
    okay = RegisterExpansion<EMobType::MechaCrab>() && okay;
    okay = RegisterExpansion<EMobType::PharaohBeetle>() && okay;
    okay = RegisterExpansion<EMobType::Tomb>() && okay;
    okay = RegisterExpansion<EMobType::Silverfish>() && okay;
    okay = RegisterExpansion<EMobType::Garbage>() && okay;
    okay = RegisterExpansion<EMobType::DiverAnt>() && okay;
    {
        CMobPrototype proto;
        proto.m_stats_factory = [](ERarity rarity) {
            SMobStats stats;
            const int rarity_level = std::clamp(GetLevel(rarity), 1, 10);
            const float scale = std::pow(5.f, static_cast<float>(rarity_level - 1));
            stats.max_health = 80.f * scale * 5.f;
            stats.radius = game_config::WorldUnits(19.f) * game_config::GetMobRadiusScaleForLevel(GetLevel(rarity));
            stats.mass = 10.f;
            stats.horizon = game_config::WorldUnits(98.f) *
                std::pow(static_cast<float>(rarity_level), game_config::mob_horizon_scale_exp);
            stats.max_velocity = game_config::WorldUnits(45.f);
            stats.acceleration = game_config::WorldUnits(105.f);
            stats.turn_speed = 5.f;
            return stats;
        };
        proto.m_base_stats = proto.m_stats_factory(ERarity::Common);
        proto.m_team = 2;
        proto.m_allow_skip_tick = true;
        okay = RegisterModMob<EModMobType::PallidAggregate, CPallidAggregateMob>(std::move(proto), EMobType::Square) && okay;
    }
    {
        CMobPrototype proto;
        proto.m_team = 2;
        proto.m_stats_factory = [](ERarity rarity) { return ExpansionStats(EMobType::Ghost, rarity); };
        proto.m_flower_stats_factory = [](ERarity rarity) {
            SFlowerStats stats;
            static_cast<SMobStats&>(stats) = ExpansionStats(EMobType::Ghost, rarity);
            stats.petal_rotation_speed = game_config::mob_player_flower_petal_rotation_speed;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CGhostController>(); };
        okay = RegisterMobPrototype<EMobType::Ghost, CGhostFlower>(std::move(proto)) && okay;
    }
    okay = RegisterExpansionBody<EModMobType::CentipedeBody, EMobType::Centipede>() && okay;
    okay = RegisterExpansionBody<EModMobType::EvilCentipedeBody, EMobType::EvilCentipede>() && okay;
    okay = RegisterExpansionBody<EModMobType::DesertCentipedeBody, EMobType::DesertCentipede>() && okay;
    okay = RegisterExpansionBody<EModMobType::HelCentipedeBody, EMobType::HelCentipede>() && okay;
    okay = RegisterExpansionBody<EModMobType::LeechBody, EMobType::Leech>() && okay;
    if (!okay) error = "Failed to register expansion mobs";
    return okay;
}
