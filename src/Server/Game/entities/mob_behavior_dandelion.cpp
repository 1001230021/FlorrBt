#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CDandelionMob::CollectTransferDependencies(std::vector<SEntityHandle>& output) const
{
    if (!GameWorld()) return;
    for (const SEntityHandle& ref : m_loaded_missile_refs)
    {
        const auto* missile = dynamic_cast<const CDandelionMissile*>(GameWorld()->ResolveEntity(ref));
        if (missile && !missile->IsMarkedForDes() && !missile->IsDead() &&
            missile->GetOwner() == this && missile->IsAttachedToOwner())
            output.push_back(ref);
    }
}

void CDandelionMob::RemapTransferredReferences(TEntityHandleRemap mapping) noexcept
{
    CAttackableBasicMob::RemapTransferredReferences(mapping);
    for (auto& ref : m_loaded_missile_refs) ref = RemapTransferredHandle(ref, mapping);
}

void CDandelionMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CJsonOwner missiles = MakeJsonArray();
    for (int index = 0; index < missile_capacity; ++index)
    {
        CJsonOwner missile = MakeJsonObject();
        CSnapshotWriter missile_writer(missile.get());
        missile_writer.Field("index", index);
        const SEntityHandle& ref = m_loaded_missile_refs[index];
        missile_writer.Field("id", ref.id);
        missile_writer.UInt64("generation", ref.generation);
        missile_writer.Field("world_id", ref.world_id);
        missile_writer.UInt64("world_instance_generation", ref.world_instance_generation);
        AppendJson(missiles.get(), missile.release());
    }
    writer.Node("loaded_missiles", missiles.release());
    writer.Field("spawned_initial_missiles", m_spawned_initial_missiles);
    writer.Field("attack_committed", m_attack_committed);
    writer.Field("fire_active", m_fire_active);
    writer.Field("fire_timer", m_fire_timer);
    writer.Field("next_fire_index", m_next_fire_index);
}

bool CDandelionMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_loaded_missile_refs.fill({});
    const json_t* missiles = reader.Node("loaded_missiles");
    if (json_is_array(missiles))
    {
        const size_t count = std::min(json_array_size(missiles), static_cast<size_t>(missile_capacity));
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader missile(json_array_get(missiles, i));
            const int index = missile.Int("index", -1);
            if (index < 0 || index >= missile_capacity) continue;
            SEntityHandle ref;
            ref.id = missile.Int("id", -1);
            ref.generation = missile.UInt64("generation");
            ref.world_id = missile.UInt32("world_id");
            ref.world_instance_generation = missile.UInt64("world_instance_generation");
            const bool has_world_identity = missile.Has("world_id") && missile.Has("world_instance_generation");
            if (GameWorld() && ref.IsValid() && !has_world_identity)
            {
                if (CEntity* entity = GameWorld()->GetEntity(ref.id, ref.generation)) ref = entity->GetHandle();
                else ref = {};
            }
            else if (!ref.IsValid() && GameWorld() && ref.id >= 0 && !has_world_identity)
            {
                if (CEntity* entity = GameWorld()->GetEntity(ref.id)) ref = entity->GetHandle();
            }
            m_loaded_missile_refs[index] = ref;
        }
    }
    m_spawned_initial_missiles = reader.Bool("spawned_initial_missiles", m_spawned_initial_missiles);
    m_attack_committed = reader.Bool("attack_committed", m_attack_committed);
    m_fire_active = reader.Bool("fire_active", m_fire_active);
    m_fire_timer = FiniteNonNegative(reader.Float("fire_timer", m_fire_timer));
    m_next_fire_index = std::clamp(reader.Int("next_fire_index", m_next_fire_index), 0, missile_capacity - 1);
    return true;
}

void CDandelionMob::OnTickActions(float dt)
{
    UpdateMissiles(dt);
}

void CDandelionMob::OnTickMotion(float dt)
{
    CAttackableBasicMob::OnTickMotion(dt);
    m_vel *= game_config::mob_stop_damping;
    if (LengthSq(m_vel) <= game_config::mob_stop_velocity_epsilon) m_vel = { 0.f, 0.f };
}

void CDandelionMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    float old_health = Health();
    CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
    if (old_health > Health() && old_health > 0.f) TryAttack(attacker);
}

bool CDandelionMob::TryAttack(CEntity*)
{
    if (!GameWorld() || IsMarkedForDes() || IsDead() || m_attack_committed) return false;

    if (!m_spawned_initial_missiles)
    {
        SpawnInitialMissiles();
        m_spawned_initial_missiles = true;
    }
    if (!HasLoadedMissile()) return false;

    m_attack_committed = true;
    m_fire_active = true;
    m_fire_timer = 0.f;
    m_attacking = true;
    m_defending = false;
    return true;
}

void CDandelionMob::OnBeforeRemoved(EEntityRemovalReason reason)
{
    if (reason == EEntityRemovalReason::Defeated)
    {
        // 击杀时一次发射全部已装填弹药。
        if (!m_spawned_initial_missiles)
        {
            SpawnInitialMissiles();
            m_spawned_initial_missiles = true;
        }
        while (FireNextMissile())
        {
        }
    } else
    {
        // 其他移除原因只销毁弹药，不触发死亡发射。
        for (int index = 0; index < missile_capacity; ++index)
        {
            CDandelionMissile* missile = FindMissile(index);
            if (!missile) continue;
            missile->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
            m_loaded_missile_refs[index] = {};
        }
    }
    RemoveTag(EEntityTag::ClearOwnedEntitiesOnDestroy);
}

float CDandelionMob::MissileRadius() const
{
    float radius_scale =
        Radius() / std::max(game_config::entity_collision_epsilon, game_config::mob_dandelion_radius);
    return game_config::mob_dandelion_missile_radius * radius_scale;
}

float CDandelionMob::MissileDamage() const
{
    return game_config::mob_dandelion_missile_base_damage *
           RarityPowScale(GetRarity(), game_config::mob_damage_scale_base);
}

float CDandelionMob::MissileHealth() const
{
    return game_config::mob_dandelion_missile_base_health * GetMobHealthScaleForRarity(GetRarity());
}

CDandelionMissile* CDandelionMob::FindMissile(int index)
{
    if (!GameWorld() || index < 0 || index >= missile_capacity || !m_loaded_missile_refs[index].IsValid()) return nullptr;

    CEntity* entity = GameWorld()->ResolveEntity(m_loaded_missile_refs[index]);
    auto* missile = dynamic_cast<CDandelionMissile*>(entity);
    if (!missile || missile->IsMarkedForDes() || missile->GetOwner() != this || !missile->IsAttachedToOwner())
    {
        m_loaded_missile_refs[index] = {};
        return nullptr;
    }
    return missile;
}

bool CDandelionMob::HasLoadedMissile()
{
    const int count = MissileCount();
    for (int i = 0; i < count; ++i)
    {
        if (FindMissile(i)) return true;
    }
    return false;
}

void CDandelionMob::SpawnInitialMissiles()
{
    CGameWorld* world = GameWorld();
    if (!world) return;

    const int count = MissileCount();
    if (count <= 0) return;

    const float radius = MissileRadius();
    const float damage = MissileDamage();
    const float health = MissileHealth();
    const float lifetime = std::max(game_config::server_fixed_dt, game_config::mob_dandelion_missile_lifetime);
    for (int i = 0; i < count; ++i)
    {
        if (FindMissile(i)) continue;

        float attach_angle = 2.f * game_config::pi * static_cast<float>(i) / static_cast<float>(count);
        florrbt::Vector2f direction = { std::cos(FacingAngle() + attach_angle),
                                   std::sin(FacingAngle() + attach_angle) };
        florrbt::Vector2f pos = Pos() + direction * (Radius() * game_config::mob_dandelion_missile_attach_offset);
        auto missile = std::make_unique<CDandelionMissile>(world, pos, radius, attach_angle, damage, health,
                                                           lifetime, GetRarity(), this);
        missile->SetTeam(Team());
        missile->Mass() = game_config::GetMobProjectileMassForLevel(GetLevel(GetRarity()));
        missile->AttachToOwner();

        CEntity* inserted = world->InsertEntity(std::move(missile));
        if (!inserted) continue;
        m_loaded_missile_refs[i] = inserted->GetHandle();
    }
}

void CDandelionMob::UpdateMissiles(float dt)
{
    if (!GameWorld() || IsMarkedForDes() || IsDead()) return;

    if (!m_spawned_initial_missiles)
    {
        SpawnInitialMissiles();
        m_spawned_initial_missiles = true;
    }

    if (!m_fire_active) return;
    m_fire_timer = std::max(0.f, m_fire_timer - dt);
    if (m_fire_timer > 0.f) return;

    if (FireNextMissile())
    {
        m_fire_timer = std::max(game_config::server_fixed_dt, game_config::mob_dandelion_missile_fire_interval);
        return;
    }
    m_fire_active = false;
    m_attacking = false;
}

bool CDandelionMob::FireNextMissile()
{
    const int count = MissileCount();
    if (count <= 0 || !GameWorld()) return false;

    for (int attempt = 0; attempt < count; ++attempt)
    {
        int index = m_next_fire_index % count;
        m_next_fire_index = (m_next_fire_index + 1) % count;

        CDandelionMissile* missile = FindMissile(index);
        if (!missile) continue;

        florrbt::Vector2f direction = missile->Pos() - Pos();
        if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        {
            float angle = FacingAngle() + missile->GetAttachAngle();
            direction = { std::cos(angle), std::sin(angle) };
        }

        float len = Length(direction);
        if (len <= game_config::entity_collision_epsilon) direction = { 1.f, 0.f };
        else direction /= len;

        missile->PrevPos() = missile->Pos();
        missile->SetTeam(Team());
        if (!missile->Fire(direction, game_config::mob_dandelion_missile_speed,
                           game_config::mob_dandelion_missile_lifetime))
        {
            m_loaded_missile_refs[index] = {};
            continue;
        }

        m_loaded_missile_refs[index] = {};
        return true;
    }

    return false;
}

} // namespace mob_behavior_detail
