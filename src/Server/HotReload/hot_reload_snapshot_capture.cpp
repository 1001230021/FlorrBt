#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
CJsonOwner CaptureFlower(const CFlower& flower)
{
    CJsonOwner result = MakeJsonObject();
    CSnapshotWriter writer(result.get());
    writer.Field("shield", flower.GetShield());
    writer.Field("mana", flower.Mana());
    writer.Field("petal_rotation_angle", flower.GetStoredPetalRotationAngle());
    writer.Field("total_copies", flower.m_total_copies);
    writer.Field("petals_suspended", flower.HasPendingPetalReload());

    CJsonOwner slots = MakeJsonArray();
    for (const CPetalSlot& slot : flower.GetSlots())
    {
        CJsonOwner slot_value = MakeJsonObject();
        CSnapshotWriter slot_writer(slot_value.get());
        const EPetalType type = slot.m_p_proto ? slot.m_p_proto->m_type : EPetalType::None;
        slot_writer.Field("petal_type", static_cast<int>(type));
        slot_writer.Field("petal_key", GetPetalTypeName(type));
        slot_writer.Field("rarity", static_cast<int>(slot.m_stored_rarity));
        slot_writer.Field("slot_index", slot.m_slot_index);
        slot_writer.UInt64("lifecycle_epoch", slot.GetLifecycleEpoch());
        slot_writer.Field("start_copy_index", slot.m_start_copy_index);
        slot_writer.Field("runtime_type", static_cast<int>(slot.m_runtime_type));
        slot_writer.Field("available", slot.m_available);
        slot_writer.Field("banned", slot.IsBanned());
        slot_writer.Field("policy_banned", slot.IsPolicyBanned());
        slot_writer.Node("bonus_active", ByteArray(slot.m_bonus_active).release());
        slot_writer.Node("reload_timers", FloatArray(slot.m_reload_timers).release());
        slot_writer.Node("reload_durations", FloatArray(slot.m_reload_durations).release());
        slot_writer.Node("reload_ignore_multiplier", ByteArray(slot.m_reload_ignore_multiplier).release());
        slot_writer.Node("spawn_cost_paid", ByteArray(slot.m_spawn_cost_paid).release());
        AppendJson(slots.get(), slot_value.release());
    }
    writer.Node("slots", slots.release());

    if (const auto* player_flower = dynamic_cast<const CPlayerFlower*>(&flower))
    {
        writer.Field("player_name", player_flower->m_name);
        writer.Field("level", player_flower->m_level);
        writer.Int64("experience", player_flower->m_exp);
        writer.Field("dead", player_flower->m_is_dead);
    }
    return result;
}

bool RestoreFlower(CFlower& flower, const json_t* value, std::string& error)
{
    CSnapshotReader reader(value);
    if (!reader.IsValid())
    {
        error = "Flower snapshot data is invalid";
        return false;
    }

    const json_t* slots = reader.Node("slots");
    const size_t slot_count = json_is_array(slots) ? json_array_size(slots) : 0;
    if (slot_count > max_snapshot_slots)
    {
        error = "Flower snapshot contains too many slots";
        return false;
    }
    flower.RestoreSlotCount(static_cast<int>(slot_count));
    auto& destination = flower.GetSlots();
    for (size_t i = 0; i < slot_count && i < destination.size(); ++i)
    {
        CSnapshotReader slot_reader(json_array_get(slots, i));
        CPetalSlot& slot = destination[i];
        EPetalType type = EPetalType::None;
        if (!ReadKnownPetalType(slot_reader, "petal_type", type, "Flower slot", error, true)) return false;
        ERarity rarity = ERarity::Null;
        if (!ReadKnownRarity(slot_reader, "rarity", rarity, "Flower slot", error, type == EPetalType::None))
            return false;
        const CPetalPrototype* prototype = type == EPetalType::None ? nullptr : FindPetalPrototype(type);
        if (type != EPetalType::None && !prototype)
        {
            error = "No petal factory registered for " + slot_reader.String("petal_key", "unknown");
            return false;
        }

        slot.ClearPetal();
        if (prototype) slot.SetPetal(prototype, static_cast<int>(i), rarity);
        else
        {
            slot.m_p_proto = nullptr;
            slot.m_stored_rarity = rarity;
            slot.m_slot_index = static_cast<int>(i);
        }
        // 槽位是结构信息，不能让快照任意指定并把脱槽花瓣挂到其他槽位。
        slot.m_slot_index = static_cast<int>(i);
        slot.RestoreLifecycleEpoch(slot_reader.UInt64("lifecycle_epoch", slot.GetLifecycleEpoch()));
        slot.m_start_copy_index = std::clamp(slot_reader.Int("start_copy_index"), -1,
                                             static_cast<int>(max_snapshot_array_entries) - 1);
        if (slot_reader.Has("runtime_type"))
        {
            if (!ReadKnownPetalType(slot_reader, "runtime_type", slot.m_runtime_type, "Flower slot runtime", error,
                                    true))
                return false;
        }
        else
            slot.m_runtime_type = type;
        slot.m_available = slot_reader.Bool("available", true);
        slot.SetPolicyBan(slot_reader.Bool("policy_banned", slot_reader.Bool("banned")));
        slot.m_bonus_active = ReadByteArray(slot_reader.Node("bonus_active"));
        slot.m_reload_timers = ReadFloatArray(slot_reader.Node("reload_timers"));
        slot.m_reload_durations = ReadFloatArray(slot_reader.Node("reload_durations"));
        slot.m_reload_ignore_multiplier = ReadByteArray(slot_reader.Node("reload_ignore_multiplier"));
        slot.m_spawn_cost_paid = ReadByteArray(slot_reader.Node("spawn_cost_paid"));
        // 副本数量由原型确定；快照数组仅恢复这些副本，不能扩大槽位。
        slot.NormalizeRuntimeState();
    }

    flower.RestoreFlowerRuntime(reader.Float("shield"), reader.Float("mana"), reader.Float("petal_rotation_angle"));
    flower.RestorePetalSuspension(reader.Bool("petals_suspended"));
    flower.m_total_copies = std::max(0, reader.Int("total_copies"));
    if (auto* player_flower = dynamic_cast<CPlayerFlower*>(&flower))
    {
        player_flower->m_name = reader.String("player_name", player_flower->m_name);
        player_flower->m_level = std::max(1, reader.Int("level", player_flower->m_level));
        player_flower->m_exp = std::max<std::int64_t>(0, reader.Int64("experience", player_flower->m_exp));
        player_flower->m_is_dead = reader.Bool("dead", player_flower->m_is_dead);
    }
    return true;
}

CJsonOwner CaptureEntityFloatMap(const std::unordered_map<SEntityHandle, float, SEntityHandleHash>& values)
{
    CJsonOwner array = MakeJsonArray();
    for (const auto& [handle, value] : values)
    {
        CJsonOwner entry = MakeJsonObject();
        CSnapshotWriter writer(entry.get());
        writer.Field("id", handle.id);
        writer.UInt64("generation", handle.generation);
        writer.Field("world_id", handle.world_id);
        writer.UInt64("world_instance_generation", handle.world_instance_generation);
        writer.Field("value", value);
        AppendJson(array.get(), entry.release());
    }
    return array;
}

void RestoreEntityFloatMap(const json_t* value, const CGameWorld* world,
                           std::unordered_map<SEntityHandle, float, SEntityHandleHash>& destination)
{
    destination.clear();
    if (!json_is_array(value) || !world) return;
    const size_t count = std::min(json_array_size(value), max_snapshot_damage_entries);
    for (size_t i = 0; i < count; ++i)
    {
        CSnapshotReader reader(json_array_get(value, i));
        const int id = reader.Int("id", -1);
        if (id < 0) continue;

        const std::uint64_t generation = reader.UInt64("generation");
        const std::uint32_t world_id = reader.UInt32("world_id");
        const std::uint64_t world_instance_generation = reader.UInt64("world_instance_generation");
        SEntityHandle handle{ id, generation, world_id, world_instance_generation };

        const bool has_world_identity = reader.Has("world_id") && reader.Has("world_instance_generation");
        // 旧句柄缺少世界身份时，在已恢复的世界中补全；带世界身份的句柄不得跨世界回退。
        if (!has_world_identity)
        {
            CEntity* entity = handle.generation != 0 ? world->GetEntity(id, handle.generation) : world->GetEntity(id);
            if (!entity) continue;
            handle = entity->GetHandle();
        }
        if (!world->ResolveEntity(handle)) continue;
        destination[handle] = reader.Float("value");
    }
}

void CaptureHandle(const CSnapshotWriter& writer, std::string_view prefix, const SEntityHandle& handle)
{
    const std::string base(prefix);
    writer.Field(base + "_id", handle.id);
    writer.UInt64(base + "_generation", handle.generation);
    writer.Field(base + "_world_id", handle.world_id);
    writer.UInt64(base + "_world_instance_generation", handle.world_instance_generation);
}

bool HasSerializedWorldIdentity(const CSnapshotReader& reader, std::string_view prefix)
{
    const std::string base(prefix);
    // 完整句柄解析失败时，不得回退到旧 ID/代数绑定其他世界的实体。
    return reader.Has(base + "_world_id") && reader.Has(base + "_world_instance_generation");
}

// 旧快照可缺少代数，按已恢复世界中的实体补全。
CEntity* ResolveRestoredEntity(CGameWorld* world, int id, std::uint64_t generation)
{
    if (!world || id < 0) return nullptr;
    return generation != 0 ? world->GetEntity(id, generation) : world->GetEntity(id);
}

SEntityHandle RestoreHandle(const CSnapshotReader& reader, std::string_view prefix, CGameWorld* world)
{
    const std::string base(prefix);
    SEntityHandle handle;
    handle.id = reader.Int(base + "_id", -1);
    handle.generation = reader.UInt64(base + "_generation");
    handle.world_id = reader.UInt32(base + "_world_id");
    handle.world_instance_generation = reader.UInt64(base + "_world_instance_generation");
    const bool has_world_identity = HasSerializedWorldIdentity(reader, prefix);
    if (world && handle.IsValid() && !has_world_identity)
    {
        if (CEntity* entity = world->GetEntity(handle.id, handle.generation)) handle = entity->GetHandle();
    }
    else if (!handle.IsValid() && world && handle.id >= 0 && !has_world_identity)
    {
        if (CEntity* entity = world->GetEntity(handle.id)) handle = entity->GetHandle();
    }
    return handle;
}

void CaptureProjectile(const CProjectile& projectile, CSnapshotWriter& writer)
{
    CaptureHandle(writer, "owner", projectile.m_owner_ref);
    writer.Field("owner_id", projectile.m_owner_ref.id);
    writer.UInt64("owner_generation", projectile.m_owner_ref.generation);
    writer.Field("velocity", projectile.m_vel);
}

void RestoreProjectile(CProjectile& projectile, const CSnapshotReader& reader)
{
    projectile.m_owner_ref = RestoreHandle(reader, "owner", projectile.GameWorld());
    if (!projectile.m_owner_ref.IsValid() && projectile.GameWorld() &&
        !HasSerializedWorldIdentity(reader, "owner"))
    {
        const int id = reader.Int("owner_id", -1);
        const std::uint64_t generation = reader.UInt64("owner_generation");
        CEntity* owner = ResolveRestoredEntity(projectile.GameWorld(), id, generation);
        projectile.m_owner_ref = owner ? owner->GetHandle() : SEntityHandle{};
    }
    projectile.m_vel = reader.Vector2("velocity");
}

CJsonOwner CaptureMob(const CMobBase& mob, std::string& error)
{
    CJsonOwner data = MakeJsonObject();
    CSnapshotWriter writer(data.get());
    writer.Field("mob_type", static_cast<int>(mob.GetMobType()));
    writer.Field("mob_key", GetMobTypeName(mob.GetMobType()));
    writer.Field("rarity", static_cast<int>(mob.GetRarity())); writer.Field("expensive", mob.IsExpensive());
    writer.Field("naturally_spawned", mob.IsNaturallySpawned());
    writer.Field("shortcut_contact", mob.IsInShortcut());
    writer.Field("shortcut_probe_radius", mob.ShortcutProbeRadius());
    CJsonOwner combat = MakeJsonObject();
    CSnapshotWriter combat_writer(combat.get());
    mob.CaptureExpansionCombatSnapshot(combat_writer);
    writer.Node("combat_runtime", combat.release());
    writer.Field("velocity", mob.m_vel);
    if (const SMobStats* stats = mob.GetBaseStats()) writer.Node("base_stats", CaptureMobBaseStats(*stats).release());

    if (const auto* attackable = dynamic_cast<const IAttackableMob*>(&mob))
    {
        writer.Field("attacking", attackable->IsAttacking());
        writer.Field("defending", attackable->IsDefending());
    }
    if (const auto* flower = dynamic_cast<const CFlower*>(&mob)) writer.Node("flower", CaptureFlower(*flower).release());

    CJsonOwner controller = CaptureController(mob.GetController());
    writer.Node("controller", controller ? controller.release() : json_null());
    writer.Field("player_control_lease", mob.HasPlayerControlLease());
    writer.Field("control_return_team", mob.ControlReturnTeam());
    CJsonOwner suspended = CaptureController(mob.SuspendedController());
    writer.Node("suspended_controller", suspended ? suspended.release() : json_null());
    if (const auto* equipment = mob.ControlReturnEquipment())
    {
        auto value = MakeJsonObject(); CSnapshotWriter saved(value.get());
        saved.Field("capacity", equipment->capacity);
        auto slots = MakeJsonArray();
        for (const auto& slot : equipment->slots)
            AppendJson(slots.get(), json_pack("[i,i,b,b]", int(slot.type), int(slot.rarity), slot.available, slot.policy_banned));
        saved.Node("slots", slots.release()); writer.Node("control_return_equipment", value.release());
    }

    CJsonOwner runtime = MakeJsonObject();
    CSnapshotWriter runtime_writer(runtime.get());
    mob.CaptureRuntimeSnapshot(runtime_writer);
    writer.Field("runtime_version", mob.RuntimeSnapshotVersion());
    writer.Node("runtime", runtime.release());

    CJsonOwner states = MakeJsonArray();
    for (const auto& state : mob.GetStates())
    {
        if (!state) continue;
        CJsonOwner state_value = CaptureState(*state, error);
        if (!state_value) return {};
        AppendJson(states.get(), state_value.release());
    }
    writer.Node("states", states.release());

    CJsonOwner damage = MakeJsonArray();
    for (const CDamageData& record : mob.GetDamageData())
    {
        if (record.m_account_name.empty()) continue;
        CJsonOwner entry = MakeJsonObject();
        CSnapshotWriter entry_writer(entry.get());
        entry_writer.Field("account_name", record.m_account_name);
        entry_writer.Field("progress_account", record.m_progress_account);
        entry_writer.Field("inventory_account", record.m_inventory_account);
        entry_writer.Field("total_damage", record.m_total_dmg);
        entry_writer.Field("reset_timer", record.m_reset_timer);
        AppendJson(damage.get(), entry.release());
    }
    writer.Node("damage", damage.release());

    if (const auto* root = dynamic_cast<const IMultiSegmentRootMob*>(&mob))
    {
        writer.Field("multi_segment_role", "root");
        writer.Field("multi_segment_state", static_cast<int>(root->SegmentAssemblyState()));
        CJsonOwner segments = MakeJsonArray();
        for (const SMobSegmentReference& reference : root->GetSegmentReferences())
        {
            CJsonOwner value = MakeJsonObject();
            CSnapshotWriter segment_writer(value.get());
            segment_writer.Field("index", reference.index);
            CaptureHandle(segment_writer, "entity", reference.entity_ref);
            AppendJson(segments.get(), value.release());
        }
        writer.Node("multi_segments", segments.release());
    } else if (const auto* body = dynamic_cast<const IMultiSegmentBodyMob*>(&mob))
    {
        writer.Field("multi_segment_role", "body");
        writer.Field("multi_segment_index", body->SegmentIndex());
        CaptureHandle(writer, "multi_segment_root", body->RootHandle());
        CaptureHandle(writer, "multi_segment_next", body->NextSegmentHandle());
    }
    return data;
}

CJsonOwner CapturePetal(const CPetal& petal)
{
    CJsonOwner data = MakeJsonObject();
    CSnapshotWriter writer(data.get());
    CaptureProjectile(petal, writer);
    writer.Field("petal_type", static_cast<int>(petal.GetPetalType()));
    writer.Field("petal_key", GetPetalTypeName(petal.GetPetalType()));
    writer.Field("rarity", static_cast<int>(petal.GetRarity())); writer.Field("expensive", petal.IsExpensive());
    writer.Field("max_slot_num", petal.m_max_slot_num);
    writer.Field("copy_index", petal.m_copy_index);
    writer.Field("slot_index", petal.m_slot_index);
    CaptureHandle(writer, "target_entity", petal.m_target_ref);
    CaptureHandle(writer, "target_release", petal.m_target_release_ref);
    writer.Field("target_entity_id", petal.m_target_ref.id);
    writer.UInt64("target_entity_generation", petal.m_target_ref.generation);
    writer.Field("target_release_id", petal.m_target_release_ref.id);
    writer.UInt64("target_release_generation", petal.m_target_release_ref.generation);
    writer.Field("target_release_timer", petal.m_target_release_timer);
    writer.Field("lifetime", petal.m_lifetime);
    writer.Field("timer", petal.m_timer);
    writer.Field("reload_override", petal.m_reload_override);
    writer.Field("reload_ignore_multiplier", petal.m_reload_ignore_multiplier);
    writer.Field("hidden", petal.m_hidden);
    writer.Field("detach_from_slot", petal.m_detach_from_slot);
    writer.Field("spawn_flight_boost", petal.m_spawn_flight_boost);
    bool linked_to_slot = false;
    if (const auto* owner = dynamic_cast<const CFlower*>(petal.GetOwner()); owner && petal.m_slot_index >= 0 &&
                                                                           petal.m_slot_index <
                                                                               static_cast<int>(owner->GetSlots().size()))
    {
        const CPetalSlot& slot = owner->GetSlots()[petal.m_slot_index];
        linked_to_slot = petal.m_copy_index >= 0 && petal.m_copy_index < static_cast<int>(slot.m_p_petals.size()) &&
                         slot.m_p_petals[petal.m_copy_index] == &petal;
    }
    writer.Field("linked_to_slot", linked_to_slot);
    writer.Node("hit_credits", CaptureEntityFloatMap(petal.m_hit_credits).release());
    if (const auto* expansion = dynamic_cast<const CExpansionPetal*>(&petal))
    {
        CJsonOwner runtime = MakeJsonObject();
        CSnapshotWriter runtime_writer(runtime.get());
        expansion->CaptureExpansionRuntime(runtime_writer);
        writer.Node("expansion", runtime.release());
    }

    if (const auto* moon = dynamic_cast<const CMoonPetal*>(&petal))
    {
        writer.Field("moon_orbit_center", moon->m_orbit_center);
        writer.Field("moon_orbit_velocity", moon->m_orbit_velocity);
        writer.Field("moon_orbit_phase", moon->m_orbit_phase);
        writer.Field("moon_orbit_initialized", moon->m_orbit_initialized);
    }

    if (const auto* egg = dynamic_cast<const CBeetleEggPetal*>(&petal))
    {
        CaptureHandle(writer, "summon", egg->m_summon_ref);
        writer.Field("summon_id", egg->m_summon_ref.id);
        writer.UInt64("summon_generation", egg->m_summon_ref.generation);
        writer.Field("has_spawned_summon", egg->m_has_spawned_summon);
    }
    if (const auto* relic = dynamic_cast<const CRelicPetal*>(&petal))
    {
        CaptureHandle(writer, "state_zone", relic->m_state_zone_ref);
        writer.Field("state_zone_id", relic->m_state_zone_ref.id);
        writer.UInt64("state_zone_generation", relic->m_state_zone_ref.generation);
    }
    if (const auto* thrown = dynamic_cast<const CThrownPetal*>(&petal))
    {
        writer.Field("thrown", thrown->m_thrown);
        writer.Field("throw_decelerates", thrown->m_throw_decelerates);
        writer.Field("destroy_when_stopped", thrown->m_destroy_when_stopped);
        writer.Field("throw_age", thrown->m_throw_age);
        writer.Field("throw_deceleration_time", thrown->m_throw_deceleration_time);
        writer.Field("throw_initial_speed", thrown->m_throw_initial_speed);
        writer.Field("throw_direction", thrown->m_throw_direction);
    }
    if (const auto* pheromone = dynamic_cast<const CEouPheromonePetal*>(&petal))
    {
        writer.Field("pheromone_team_id", pheromone->m_team_id);
        writer.Field("pheromone_group_id", pheromone->m_group_id);
    }
    if (const auto* missile = dynamic_cast<const CMissilePetal*>(&petal))
    {
        writer.Field("fired", missile->m_fired);
        writer.Field("has_fired_angle", missile->m_has_fired_angle);
        writer.Field("fired_angle", missile->m_fired_angle);
        writer.Field("fired_lifetime", missile->m_fired_lifetime);
    }
    if (const auto* trapper = dynamic_cast<const CTrapperPetal*>(&petal))
    {
        writer.Field("fire_reload_timer", trapper->m_fire_reload_timer);
        writer.Field("recoil_timer", trapper->m_recoil_timer);
    }
    if (const auto* compass = dynamic_cast<const CCompassPetal*>(&petal))
    {
        CaptureHandle(writer, "compass_target", compass->m_compass_target_ref);
        writer.Field("compass_target_id", compass->m_compass_target_ref.id);
        writer.UInt64("compass_target_generation", compass->m_compass_target_ref.generation);
        writer.Field("compass_wait_timer", compass->m_compass_wait_timer);
    }
    if (const auto* glass = dynamic_cast<const CGlassPetal*>(&petal))
        writer.Node("hit_cooldowns", CaptureEntityFloatMap(glass->m_hit_cooldowns).release());
    if (const auto* yggdrasil = dynamic_cast<const CYggdrasilPetal*>(&petal))
        writer.Field("revive_timer", yggdrasil->m_revive_timer);
    if (const auto* magic_eye = dynamic_cast<const CMagicEyePetal*>(&petal))
        writer.Field("magic_eye_trigger_cooldown", magic_eye->m_trigger_cooldown);
    if (const auto* linker = dynamic_cast<const CLinkerPetal*>(&petal))
    {
        CaptureHandle(writer, "first_target", linker->m_first_target_ref);
        CaptureHandle(writer, "chain", linker->m_chain_ref);
        writer.Field("first_target_id", linker->m_first_target_ref.id);
        writer.UInt64("first_target_generation", linker->m_first_target_ref.generation);
        writer.Field("chain_id", linker->m_chain_ref.id);
        writer.UInt64("chain_generation", linker->m_chain_ref.generation);
        writer.Field("saved_chain_health", linker->m_saved_chain_health);
        writer.Field("released_orbit_angle_offset", linker->m_released_orbit_angle_offset);
        writer.Field("charges_remaining", linker->m_charges_remaining);
        writer.Field("released_from_slot", linker->m_released_from_slot);
        writer.Field("chain_finalized", linker->m_chain_finalized);
        writer.Field("has_released_orbit_angle", linker->m_has_released_orbit_angle);
    }
    return data;
}

CJsonOwner CaptureEntity(const CEntity& entity, bool& ephemeral, std::string& error)
{
    ephemeral = false;
    if (dynamic_cast<const CStateZone*>(&entity))
    {
        ephemeral = true;
        return {};
    }

    CJsonOwner result = MakeJsonObject();
    CSnapshotWriter writer(result.get());
    writer.Field("version", 1u);
    CJsonOwner common = MakeJsonObject();
    CSnapshotWriter common_writer(common.get());
    CaptureEntityCommon(entity, common_writer);
    writer.Node("common", common.release());

    CJsonOwner data;
    if (const auto* mob = dynamic_cast<const CMobBase*>(&entity))
    {
        writer.Field("kind", "mob");
        data = CaptureMob(*mob, error);
    } else if (const auto* chain = dynamic_cast<const CChainEntity*>(&entity))
    {
        writer.Field("kind", "chain");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        const SChainEndpointRef first = chain->FirstRef();
        const SChainEndpointRef second = chain->SecondRef();
        const SChainEndpointRef lease = chain->LeaseRef();
        CaptureHandle(data_writer, "first", first);
        CaptureHandle(data_writer, "second", second);
        CaptureHandle(data_writer, "lease", lease);
        data_writer.Field("first_id", first.id);
        data_writer.UInt64("first_generation", first.generation);
        data_writer.Field("second_id", second.id);
        data_writer.UInt64("second_generation", second.generation);
        data_writer.Field("lease_id", lease.id);
        data_writer.UInt64("lease_generation", lease.generation);
        data_writer.Field("max_length", chain->MaxLength());
        data_writer.Field("max_integrity", chain->MaxIntegrity());
        data_writer.Field("integrity", chain->Integrity());
        data_writer.Field("tension", chain->Tension());
        data_writer.Field("elasticity", chain->Elasticity());
        data_writer.Field("pallid_network", chain->IsPallidNetworkEdge());
        data_writer.Field("network_age", chain->NetworkAge());
        data_writer.Field("network_width", chain->NetworkWidth());
    } else if (const auto* petal = dynamic_cast<const CPetal*>(&entity))
    {
        writer.Field("kind", "petal");
        data = CapturePetal(*petal);
    } else if (const auto* dandelion = dynamic_cast<const CDandelionMissile*>(&entity))
    {
        writer.Field("kind", "dandelion_missile");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        CaptureProjectile(*dandelion, data_writer);
        data_writer.Field("damage", dandelion->m_damage);
        data_writer.Field("lifetime", dandelion->m_lifetime);
        data_writer.Field("age", dandelion->m_age);
        data_writer.Field("decay_base_health", dandelion->m_decay_base_health);
        data_writer.Field("attached", dandelion->IsAttachedToOwner());
        data_writer.Field("attach_angle", dandelion->GetAttachAngle());
        data_writer.Field("rarity", static_cast<int>(dandelion->GetRarity())); data_writer.Field("expensive", dandelion->IsExpensive());
    } else if (const auto* missile = dynamic_cast<const CMissile*>(&entity))
    {
        writer.Field("kind", "missile");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        CaptureProjectile(*missile, data_writer);
        data_writer.Field("damage", missile->m_damage);
        data_writer.Field("lifetime", missile->m_lifetime);
        data_writer.Field("age", missile->m_age);
        data_writer.Field("decay_base_health", missile->m_decay_base_health);
        data_writer.Field("attached", missile->IsAttachedToOwner());
        if (const auto* expansion = dynamic_cast<const CExpansionMissile*>(missile))
            expansion->CaptureExpansionSnapshot(data_writer);
    } else if (const auto* trap = dynamic_cast<const CTrapProjectile*>(&entity))
    {
        writer.Field("kind", "trap_projectile");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        CaptureProjectile(*trap, data_writer);
        data_writer.Field("damage", trap->m_damage);
        data_writer.Field("lifetime", trap->m_lifetime);
        data_writer.Field("age", trap->m_age);
        data_writer.Field("rarity", static_cast<int>(trap->GetRarity())); data_writer.Field("expensive", trap->IsExpensive());
        data_writer.Field("initial_velocity", trap->m_initial_velocity);
        data_writer.Field("move_age", trap->m_move_age);
        data_writer.Field("deceleration_time", trap->m_deceleration_time);
    } else if (const auto* pollen = dynamic_cast<const CPollenProjectile*>(&entity))
    {
        writer.Field("kind", "pollen_projectile");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        CaptureProjectile(*pollen, data_writer);
        data_writer.Field("damage", pollen->m_damage);
        data_writer.Field("lifetime", pollen->m_lifetime);
        data_writer.Field("age", pollen->m_age);
        data_writer.Field("decay_base_health", pollen->m_decay_base_health);
    } else if (const auto* drop = dynamic_cast<const CDrop*>(&entity))
    {
        writer.Field("kind", "drop");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        data_writer.Field("petal_type", static_cast<int>(drop->GetType()));
        data_writer.Field("rarity", static_cast<int>(drop->GetRarity())); data_writer.Field("expensive", drop->IsExpensive());
        data_writer.Field("owner_id", drop->GetOwnerId());
        data_writer.Field("owner_account", drop->GetOwnerAccount());
        data_writer.Field("owner_inventory_account", drop->GetOwnerInventoryAccount());
        data_writer.Field("stack_num", static_cast<int>(drop->GetStackNum()));
        data_writer.Field("pickup_delay", drop->GetPickupDelay());
        data_writer.Field("merge_timer", drop->GetMergeTimer());
        data_writer.Field("lifetime", drop->GetLifetime());
        data_writer.Field("reward_account", drop->PendingRewardAccount());
        data_writer.UInt64("reward_sequence", drop->PendingRewardSequence());
        data_writer.Field("reward_experience", std::to_string(drop->PendingRewardExperience()));
    } else if (const auto* portal = dynamic_cast<const CPortal*>(&entity))
    {
        writer.Field("kind", "portal");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        data_writer.Field("target_world", portal->GetTargetWorldName());
        data_writer.Field("from_point", portal->GetFromPointName());
    } else if (const auto* ritual = dynamic_cast<const CBloodSacrificeRitual*>(&entity))
    {
        writer.Field("kind", "blood_sacrifice_ritual");
        data = MakeJsonObject();
        CSnapshotWriter data_writer(data.get());
        data_writer.Field("mob_type", static_cast<int>(ritual->GetMobType()));
        data_writer.Field("rarity", static_cast<int>(ritual->GetRarity())); data_writer.Field("expensive", ritual->IsExpensive());
        data_writer.Field("draw_duration", ritual->GetDrawDuration());
        data_writer.Field("fade_duration", ritual->GetFadeDuration());
        data_writer.Field("age", ritual->GetAge());
        data_writer.Field("spawned", ritual->HasSpawned());
    } else
    {
        error = "No entity snapshot codec registered for entity ID " + std::to_string(entity.Id());
        return {};
    }

    if (!data) return {};
    writer.Node("data", data.release());
    return result;
}

} // namespace hot_reload_snapshot_detail
