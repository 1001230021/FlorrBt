#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
bool ReadEntityIdentity(const json_t* record, int& id, std::uint64_t& generation, std::string& error)
{
    constexpr int max_restore_entity_id = 1'000'000;
    CSnapshotReader record_reader(record);
    CSnapshotReader common(record_reader.Node("common"));
    if (!record_reader.IsValid() || !common.IsValid())
    {
        error = "Entity record is not an object";
        return false;
    }
    id = common.Int("id", -1);
    generation = common.UInt64("generation");
    if (id < 0 || id > max_restore_entity_id || generation == 0 ||
        generation == std::numeric_limits<std::uint64_t>::max())
    {
        error = "Entity record has an invalid identity";
        return false;
    }
    return true;
}

bool IsDependentEntityKind(std::string_view kind)
{
    return kind == "petal" || kind == "missile" || kind == "dandelion_missile" ||
           kind == "pollen_projectile" || kind == "trap_projectile" || kind == "chain";
}

int DependentEntityRestoreStage(std::string_view kind)
{
    // 按拥有关系恢复：花朵、花瓣、投射物、chain。实体 ID 不能表达依赖顺序。
    if (kind == "petal") return 0;
    if (kind == "missile" || kind == "dandelion_missile" || kind == "pollen_projectile" ||
        kind == "trap_projectile")
        return 1;
    if (kind == "chain") return 2;
    return -1;
}

bool RestoreMobInitialState(CMobBase& mob, const CSnapshotReader& data, std::string& error)
{
    if (data.Has("base_stats"))
    {
        CSnapshotReader stats(data.Node("base_stats"));
        if (!stats.IsValid()) { error = "Mob base stats are not an object"; return false; }
        mob.RestoreBaseStats(ReadMobBaseStats(stats, *mob.GetBaseStats()));
    }
    mob.SetNaturallySpawned(data.Bool("naturally_spawned"));
    mob.RestoreShortcutContact(data.Bool("shortcut_contact"), data.Float("shortcut_probe_radius"));
    mob.m_vel = data.Vector2("velocity");

    if (auto* root = dynamic_cast<IMultiSegmentRootMob*>(&mob))
    {
        root->ClearSegmentReferences();
        const int state = std::clamp(data.Int("multi_segment_state", static_cast<int>(EMultiSegmentAssemblyState::NotStarted)),
                                     static_cast<int>(EMultiSegmentAssemblyState::NotStarted),
                                     static_cast<int>(EMultiSegmentAssemblyState::Failed));
        root->SetSegmentAssemblyState(static_cast<EMultiSegmentAssemblyState>(state));
        if (const json_t* segments = data.Node("multi_segments"); json_is_array(segments))
        {
            if (!CheckSnapshotArrayLimit(segments, max_snapshot_array_entries, "Mob segment list", error)) return false;
            const size_t count = json_array_size(segments);
            for (size_t i = 0; i < count; ++i)
            {
                CSnapshotReader segment(json_array_get(segments, i));
                if (!segment.IsValid()) continue;
                const int index = segment.Int("index", -1);
                if (index <= 0) continue;
                root->RestoreSegmentReference(RestoreHandle(segment, "entity", mob.GameWorld()), index);
            }
        }
    } else if (auto* body = dynamic_cast<IMultiSegmentBodyMob*>(&mob))
    {
        const int index = data.Int("multi_segment_index", -1);
        body->SetRootReference(RestoreHandle(data, "multi_segment_root", mob.GameWorld()), index);
        body->SetNextSegmentReference(RestoreHandle(data, "multi_segment_next", mob.GameWorld()));
    }

    if (auto* attackable = dynamic_cast<IAttackableMob*>(&mob))
    {
        attackable->SetAttacking(data.Bool("attacking"));
        attackable->SetDefending(data.Bool("defending"));
    }
    if (auto* flower = dynamic_cast<CFlower*>(&mob))
    {
        auto* ghost = dynamic_cast<CGhostFlower*>(flower);
        const CSnapshotReader old_runtime(data.Node("runtime"));
        const bool legacy_ghost = ghost && !data.Has("flower") && data.UInt32("runtime_version", 1) == 1 &&
            json_is_integer(old_runtime.Node("phase")) && old_runtime.Int("phase") == 0 && json_is_array(old_runtime.Node("pearls"));
        if (legacy_ghost) ghost->MarkLegacySnapshotLayout();
        else if (!RestoreFlower(*flower, data.Node("flower"), error)) return false;
    }
    CSnapshotReader runtime(data.Node("runtime"));
    mob.RestoreExpansionCombatSnapshot(CSnapshotReader(data.Node("combat_runtime")));
    if (!runtime.IsValid())
    {
        error = "Mob runtime snapshot is invalid";
        return false;
    }
    // 全部对象建立身份后再恢复运行时句柄，允许引用花瓣、投射物及后创建的生物。
    return true;
}

bool CreateIndependentEntity(CGameWorld& world, const json_t* record, std::string& error)
{
    CSnapshotReader record_reader(record);
    const std::uint32_t version = record_reader.UInt32("version", 1);
    if (version != 1)
    {
        error = "Unsupported entity record version " + std::to_string(version);
        return false;
    }
    const std::string kind = record_reader.String("kind");
    if (IsDependentEntityKind(kind)) return true;

    int id = -1;
    std::uint64_t generation = 0;
    if (!ReadEntityIdentity(record, id, generation, error)) return false;
    CSnapshotReader common(record_reader.Node("common"));
    CSnapshotReader data(record_reader.Node("data"));
    const florrbt::Vector2f pos = common.Vector2("pos");
    std::unique_ptr<CEntity> entity;

    if (kind == "mob")
    {
        EMobType type = EMobType::None;
        ERarity rarity = ERarity::Null;
        bool expensive = false;
        if (!ReadKnownMobType(data, "mob_type", type, "Mob entity", error) ||
            !ReadEntityRarity(data, "rarity", rarity, expensive, "Mob entity", error))
            return false;
        std::unique_ptr<CMobBase> mob =
            CreateMob(type, &world, pos, rarity, false);
        if (!mob)
        {
            error = "No mob factory registered for " + data.String("mob_key", "unknown");
            return false;
        }
        mob->MarkExpensive(expensive);
        RestoreEntityCommon(*mob, common);
        if (!RestoreMobInitialState(*mob, data, error)) return false;
        entity = std::move(mob);
    } else if (kind == "drop")
    {
        EPetalType petal_type = EPetalType::None;
        ERarity rarity = ERarity::Null;
        bool expensive = false;
        if (!ReadKnownPetalType(data, "petal_type", petal_type, "Drop entity", error) ||
            !ReadEntityRarity(data, "rarity", rarity, expensive, "Drop entity", error))
            return false;
        auto drop = std::make_unique<CDrop>(&world, pos, petal_type, rarity, data.Int("owner_id", -1),
                                            data.Float("lifetime"),
                                            static_cast<std::uint16_t>(std::clamp(data.Int("stack_num", 1), 0, 65535)));
        drop->MarkExpensive(expensive);
        drop->RestoreRuntime(data.Float("pickup_delay"), data.Float("merge_timer"), data.Float("lifetime"));
        const auto reward_experience = data.String("reward_experience", "0");
        std::int64_t parsed_reward_experience = 0;
        const auto parsed = std::from_chars(reward_experience.data(), reward_experience.data() + reward_experience.size(), parsed_reward_experience);
        if (parsed.ec != std::errc{} || parsed.ptr != reward_experience.data() + reward_experience.size() ||
            !drop->RestorePendingReward(data.String("reward_account"), data.UInt64("reward_sequence"), parsed_reward_experience))
        { error = "Invalid pending drop reward"; return false; }
        // 旧数字 ID 无法证明私有掉落的账号归属，不能绑定到可能复用该 ID 的玩家。
        drop->RestoreOwnerAccount(data.String("owner_account"));
        drop->RestoreOwnerInventoryAccount(data.String("owner_inventory_account", data.String("owner_progress_account", drop->GetOwnerAccount())));
        entity = std::move(drop);
    } else if (kind == "portal")
    {
        auto portal = std::make_unique<CPortal>(&world, pos, common.Float("radius"), data.String("target_world"));
        portal->SetFromPointName(data.String("from_point"));
        entity = std::move(portal);
    } else if (kind == "blood_sacrifice_ritual")
    {
        EMobType mob_type = EMobType::None;
        ERarity rarity = ERarity::Null;
        bool expensive = false;
        if (!ReadKnownMobType(data, "mob_type", mob_type, "Blood sacrifice ritual", error) ||
            !ReadEntityRarity(data, "rarity", rarity, expensive, "Blood sacrifice ritual", error))
            return false;
        auto ritual = std::make_unique<CBloodSacrificeRitual>(&world, pos, mob_type, rarity,
                                                              data.Float("draw_duration"));
        ritual->MarkExpensive(expensive);
        ritual->RestoreRuntime(data.Float("draw_duration"), data.Float("fade_duration"), data.Float("age"),
                               data.Bool("spawned"));
        entity = std::move(ritual);
    } else
    {
        error = "No entity factory registered for snapshot kind " + kind;
        return false;
    }

    RestoreEntityCommon(*entity, common);
    if (!world.InsertEntityWithIdentity(std::move(entity), id, generation))
    {
        error = "Failed to insert restored entity ID " + std::to_string(id);
        return false;
    }
    return true;
}

void RestorePetalRuntime(CPetal& petal, const CSnapshotReader& data, EPetalType type, ERarity rarity, bool expensive)
{
    RestoreProjectile(petal, data);
    petal.SetPetalType(type);
    petal.InitializeRarity(rarity);
    petal.MarkExpensive(expensive);
    petal.m_max_slot_num = std::clamp(data.Int("max_slot_num"), 0, static_cast<int>(max_snapshot_array_entries));
    petal.m_copy_index = std::clamp(data.Int("copy_index"), -1,
                                    static_cast<int>(max_snapshot_array_entries) - 1);
    petal.m_slot_index = data.Int("slot_index", -1);
    if (const auto* owner = dynamic_cast<const CFlower*>(petal.GetOwner()); owner)
    {
        if (petal.m_slot_index < 0 || petal.m_slot_index >= static_cast<int>(owner->GetSlots().size()))
            petal.m_slot_index = -1;
    }
    petal.m_target_ref = RestoreHandle(data, "target_entity", petal.GameWorld());
    petal.m_target_release_ref = RestoreHandle(data, "target_release", petal.GameWorld());
    if (!petal.m_target_ref.IsValid() && petal.GameWorld() &&
        !HasSerializedWorldIdentity(data, "target_entity"))
    {
        const int id = data.Int("target_entity_id", -1);
        const std::uint64_t generation = data.UInt64("target_entity_generation");
        if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
            petal.m_target_ref = entity->GetHandle();
    }
    if (!petal.m_target_release_ref.IsValid() && petal.GameWorld() &&
        !HasSerializedWorldIdentity(data, "target_release"))
    {
        const int id = data.Int("target_release_id", -1);
        const std::uint64_t generation = data.UInt64("target_release_generation");
        if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
            petal.m_target_release_ref = entity->GetHandle();
    }
    petal.m_target_release_timer = data.Float("target_release_timer");
    petal.m_lifetime = data.Float("lifetime");
    petal.m_timer = data.Float("timer");
    petal.m_reload_override = data.Float("reload_override", -1.f);
    petal.m_reload_ignore_multiplier = data.Bool("reload_ignore_multiplier");
    petal.m_hidden = data.Bool("hidden");
    petal.m_detach_from_slot = data.Bool("detach_from_slot");
    petal.m_spawn_flight_boost = data.Bool("spawn_flight_boost");
    RestoreEntityFloatMap(data.Node("hit_credits"), petal.GameWorld(), petal.m_hit_credits);

    if (auto* moon = dynamic_cast<CMoonPetal*>(&petal))
    {
        moon->m_orbit_center = data.Vector2("moon_orbit_center");
        // 旧快照只有轨道总速度，没有外部漂移。
        moon->m_orbit_velocity = data.Vector2("moon_orbit_velocity", petal.m_vel);
        moon->m_orbit_phase = data.Float("moon_orbit_phase", game_config::pi);
        moon->m_orbit_initialized = data.Bool("moon_orbit_initialized");
    }

    if (auto* egg = dynamic_cast<CBeetleEggPetal*>(&petal))
    {
        egg->m_summon_ref = RestoreHandle(data, "summon", petal.GameWorld());
        if (!egg->m_summon_ref.IsValid() && petal.GameWorld() &&
            !HasSerializedWorldIdentity(data, "summon"))
        {
            const int id = data.Int("summon_id", -1);
            const std::uint64_t generation = data.UInt64("summon_generation");
            if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
                egg->m_summon_ref = entity->GetHandle();
        }
        egg->m_has_spawned_summon = data.Bool("has_spawned_summon");
    }
    if (auto* relic = dynamic_cast<CRelicPetal*>(&petal))
    {
        relic->m_state_zone_ref = RestoreHandle(data, "state_zone", petal.GameWorld());
        if (!relic->m_state_zone_ref.IsValid() && petal.GameWorld() &&
            !HasSerializedWorldIdentity(data, "state_zone"))
        {
            const int id = data.Int("state_zone_id", -1);
            const std::uint64_t generation = data.UInt64("state_zone_generation");
            if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
                relic->m_state_zone_ref = entity->GetHandle();
        }
    }
    if (auto* thrown = dynamic_cast<CThrownPetal*>(&petal))
    {
        thrown->m_thrown = data.Bool("thrown");
        thrown->m_throw_decelerates = data.Bool("throw_decelerates", true);
        thrown->m_destroy_when_stopped = data.Bool("destroy_when_stopped");
        thrown->m_throw_age = data.Float("throw_age");
        thrown->m_throw_deceleration_time = data.Float("throw_deceleration_time");
        thrown->m_throw_initial_speed = data.Float("throw_initial_speed");
        thrown->m_throw_direction = data.Vector2("throw_direction", { 1.f, 0.f });
    }
    if (auto* pheromone = dynamic_cast<CEouPheromonePetal*>(&petal))
    {
        pheromone->m_team_id = data.Int("pheromone_team_id", 0);
        pheromone->m_group_id = data.Int("pheromone_group_id", 0);
    }
    if (auto* missile = dynamic_cast<CMissilePetal*>(&petal))
    {
        missile->m_fired = data.Bool("fired");
        missile->m_has_fired_angle = data.Bool("has_fired_angle");
        missile->m_fired_angle = data.Float("fired_angle");
        missile->m_fired_lifetime = data.Float("fired_lifetime");
    }
    if (auto* trapper = dynamic_cast<CTrapperPetal*>(&petal))
    {
        trapper->m_fire_reload_timer = data.Float("fire_reload_timer", game_config::default_trapper_fire_interval);
        trapper->m_recoil_timer = data.Float("recoil_timer");
    }
    if (auto* compass = dynamic_cast<CCompassPetal*>(&petal))
    {
        compass->m_compass_target_ref = RestoreHandle(data, "compass_target", petal.GameWorld());
        if (!compass->m_compass_target_ref.IsValid() && petal.GameWorld() &&
            !HasSerializedWorldIdentity(data, "compass_target"))
        {
            const int id = data.Int("compass_target_id", -1);
            const std::uint64_t generation = data.UInt64("compass_target_generation");
            if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
                compass->m_compass_target_ref = entity->GetHandle();
        }
        compass->m_compass_wait_timer = data.Float("compass_wait_timer");
    }
    if (auto* glass = dynamic_cast<CGlassPetal*>(&petal))
        RestoreEntityFloatMap(data.Node("hit_cooldowns"), petal.GameWorld(), glass->m_hit_cooldowns);
    if (auto* yggdrasil = dynamic_cast<CYggdrasilPetal*>(&petal))
        yggdrasil->m_revive_timer = data.Float("revive_timer");
    if (auto* magic_eye = dynamic_cast<CMagicEyePetal*>(&petal))
        magic_eye->m_trigger_cooldown = std::max(0.f, data.Float("magic_eye_trigger_cooldown"));
    if (auto* linker = dynamic_cast<CLinkerPetal*>(&petal))
    {
        linker->m_first_target_ref = RestoreHandle(data, "first_target", petal.GameWorld());
        linker->m_chain_ref = RestoreHandle(data, "chain", petal.GameWorld());
        if (!linker->m_first_target_ref.IsValid() && petal.GameWorld() &&
            !HasSerializedWorldIdentity(data, "first_target"))
        {
            const int id = data.Int("first_target_id", -1);
            const std::uint64_t generation = data.UInt64("first_target_generation");
            if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
                linker->m_first_target_ref = entity->GetHandle();
        }
        if (!linker->m_chain_ref.IsValid() && petal.GameWorld() &&
            !HasSerializedWorldIdentity(data, "chain"))
        {
            const int id = data.Int("chain_id", -1);
            const std::uint64_t generation = data.UInt64("chain_generation");
            if (CEntity* entity = ResolveRestoredEntity(petal.GameWorld(), id, generation))
                linker->m_chain_ref = entity->GetHandle();
        }
        linker->m_saved_chain_health = data.Float("saved_chain_health");
        linker->m_released_orbit_angle_offset = data.Float("released_orbit_angle_offset");
        linker->m_charges_remaining = data.Int("charges_remaining", 2);
        linker->m_released_from_slot = data.Bool("released_from_slot");
        linker->m_chain_finalized = data.Bool("chain_finalized");
        linker->m_has_released_orbit_angle = data.Bool("has_released_orbit_angle");
    }
}

bool CreateDependentEntity(CGameWorld& world, const json_t* record, std::string& error)
{
    CSnapshotReader record_reader(record);
    const std::string kind = record_reader.String("kind");
    if (!IsDependentEntityKind(kind)) return true;

    int id = -1;
    std::uint64_t generation = 0;
    if (!ReadEntityIdentity(record, id, generation, error)) return false;
    CSnapshotReader common(record_reader.Node("common"));
    CSnapshotReader data(record_reader.Node("data"));
    const florrbt::Vector2f pos = common.Vector2("pos");
    SEntityHandle owner_ref = RestoreHandle(data, "owner", &world);
    CEntity* owner = world.ResolveEntity(owner_ref);
    if (!owner && !HasSerializedWorldIdentity(data, "owner"))
    {
        const int owner_id = data.Int("owner_id", -1);
        const std::uint64_t owner_generation = data.UInt64("owner_generation");
        owner = ResolveRestoredEntity(&world, owner_id, owner_generation);
    }
    std::unique_ptr<CEntity> entity;

    const bool legacy_ghost_petal = kind == "missile" &&
        data.Int("expansion_kind", -1) == static_cast<int>(EExpansionMissileKind::GhostPetal) &&
        dynamic_cast<CGhostFlower*>(owner);
    if (legacy_ghost_petal)
    {
        auto* ghost = static_cast<CGhostFlower*>(owner);
        const int index = data.Int("orbit_index", -1);
        if (index < 0 || index >= static_cast<int>(ghost->GetSlots().size()))
        { error = "Invalid legacy Ghost petal slot"; return false; }
        const auto& slot = ghost->GetSlots()[index];
        if (!slot.m_p_proto || slot.m_p_proto->m_type != EPetalType::Basic)
        { error = "Legacy Ghost petal does not match its Basic slot"; return false; }
        const auto* basic = FindPetalPrototype(EPetalType::Basic);
        if (!basic || !basic->m_factory) { error = "Missing Basic petal factory"; return false; }
        auto petal = basic->m_factory(ghost, index, ghost->GetRarity());
        petal->m_copy_index = 0; petal->m_max_slot_num = 1; petal->RefreshOrbitAnchor(ghost);
        entity = std::move(petal);
    }
    else if (kind == "chain")
    {
        const SEntityHandle first_ref = RestoreHandle(data, "first", &world);
        const SEntityHandle second_ref = RestoreHandle(data, "second", &world);
        const SEntityHandle lease_ref = RestoreHandle(data, "lease", &world);
        CEntity* first = world.ResolveEntity(first_ref);
        CEntity* second = world.ResolveEntity(second_ref);
        CEntity* lease = world.ResolveEntity(lease_ref);
        if (!first && !HasSerializedWorldIdentity(data, "first"))
            first = ResolveRestoredEntity(&world, data.Int("first_id", -1), data.UInt64("first_generation"));
        if (!second && !HasSerializedWorldIdentity(data, "second"))
            second = ResolveRestoredEntity(&world, data.Int("second_id", -1), data.UInt64("second_generation"));
        if (!lease && !HasSerializedWorldIdentity(data, "lease"))
            lease = ResolveRestoredEntity(&world, data.Int("lease_id", -1), data.UInt64("lease_generation"));
        if (!first || !second || first == second)
        {
            error = "Cannot restore chain " + std::to_string(id) + ": endpoint is missing or duplicated";
            return false;
        }
        if (lease_ref.IsValid() && !lease)
        {
            error = "Cannot restore chain " + std::to_string(id) + ": lease owner is missing";
            return false;
        }
        auto chain = std::make_unique<CChainEntity>(&world, *first, *second, data.Float("max_length"),
                                                    data.Float("max_integrity", 1.f),
                                                    data.Float("elasticity", game_config::default_linker_chain_elasticity),
                                                    lease, data.Bool("pallid_network"));
        chain->RestoreState(data.Float("integrity", data.Float("max_integrity", 1.f)), data.Float("tension"));
        chain->RestoreNetworkState(data.Float("network_age"), data.Float("network_width"));
        entity = std::move(chain);
    } else if (kind == "petal")
    {
        auto* flower = dynamic_cast<CFlower*>(owner);
        EPetalType type = EPetalType::None;
        ERarity rarity = ERarity::Null;
        bool expensive = false;
        if (!ReadKnownPetalType(data, "petal_type", type, "Petal entity", error) ||
            !ReadEntityRarity(data, "rarity", rarity, expensive, "Petal entity", error))
            return false;
        const CPetalPrototype* prototype = FindPetalPrototype(type);
        if (!flower || !prototype || !prototype->m_factory)
        {
            error = "Cannot restore petal " + data.String("petal_key", "unknown") + " without its owner/factory";
            return false;
        }
        const int requested_slot = data.Int("slot_index", -1);
        const int factory_slot = requested_slot >= 0 && requested_slot < static_cast<int>(flower->GetSlots().size())
                                     ? requested_slot
                                     : -1;
        std::unique_ptr<CPetal> petal = prototype->m_factory(flower, factory_slot, rarity);
        // 王冠授予的 Basic 保留宿主外的伤害归属及租约，因此也使用扩展实体。
        if (data.Has("expansion") && !dynamic_cast<CExpansionPetal*>(petal.get()))
        {
            const auto stats = prototype->m_p_behavior->GetPetalStats(rarity);
            petal = std::make_unique<CExpansionPetal>(stats.radius, flower, factory_slot, stats, type);
        }
        if (!petal)
        {
            error = "Petal factory failed for " + data.String("petal_key", "unknown");
            return false;
        }
        RestorePetalRuntime(*petal, data, type, rarity, expensive);
        if (data.Has("expansion"))
        {
            CSnapshotReader runtime(data.Node("expansion"));
            if (!runtime.IsValid() || !static_cast<CExpansionPetal*>(petal.get())->RestoreExpansionRuntime(runtime, error))
            {
                if (error.empty()) error = "Invalid expansion petal runtime";
                return false;
            }
        }
        entity = std::move(petal);
    } else if (kind == "missile" || kind == "dandelion_missile")
    {
        florrbt::Vector2f direction = data.Vector2("velocity", { 1.f, 0.f });
        const float length = std::sqrt(std::max(0.f, LengthSq(direction)));
        if (length > 0.f) direction /= length;
        else direction = { 1.f, 0.f };
        if (kind == "dandelion_missile")
        {
            ERarity rarity = ERarity::Null;
            bool expensive = false;
            if (!ReadEntityRarity(data, "rarity", rarity, expensive, "Dandelion missile", error)) return false;
            entity = std::make_unique<CDandelionMissile>(
                &world, pos, common.Float("radius"), data.Float("attach_angle"), data.Float("damage"),
                common.Float("health", 1.f), data.Float("lifetime"), rarity, owner);
            entity->MarkExpensive(expensive);
        } else if (data.Has("expansion_kind"))
        {
            const int kind_id = data.Int("expansion_kind", -1);
            ERarity rarity = ERarity::Null;
            bool expensive = false;
            if (kind_id < 0 || kind_id > static_cast<int>(EExpansionMissileKind::HelWasp) ||
                !ReadEntityRarity(data, "expansion_rarity", rarity, expensive, "Expansion missile", error))
            {
                if (error.empty()) error = "Invalid expansion missile kind";
                return false;
            }
            auto missile = std::make_unique<CExpansionMissile>(
                &world, pos, common.Float("radius"), direction, 0.f, data.Float("damage"),
                common.Float("health", 1.f), data.Float("lifetime"), owner,
                static_cast<EExpansionMissileKind>(kind_id), rarity);
            if (!missile->RestoreExpansionSnapshot(data, error)) return false;
            missile->MarkExpensive(expensive);
            entity = std::move(missile);
        } else
        {
            entity = std::make_unique<CMissile>(&world, pos, common.Float("radius"), direction, 0.f,
                                                data.Float("damage"), common.Float("health", 1.f),
                                                data.Float("lifetime"), owner);
        }
        auto* missile = static_cast<CMissile*>(entity.get());
        RestoreProjectile(*missile, data);
        missile->AllowSkipTick() = false;
        missile->m_damage = data.Float("damage");
        missile->m_lifetime = data.Float("lifetime");
        missile->m_age = data.Float("age");
        missile->m_decay_base_health = data.Float("decay_base_health", common.Float("health", 1.f));
        missile->RestoreAttachedToOwner(data.Bool("attached"));
    } else if (kind == "trap_projectile")
    {
        ERarity rarity = ERarity::Null;
        bool expensive = false;
        if (!ReadEntityRarity(data, "rarity", rarity, expensive, "Trap projectile", error)) return false;
        const florrbt::Vector2f initial_velocity = data.Vector2("initial_velocity");
        const float initial_speed = std::sqrt(std::max(0.f, LengthSq(initial_velocity)));
        const florrbt::Vector2f direction = initial_speed > game_config::entity_collision_epsilon
                                           ? initial_velocity / initial_speed
                                           : florrbt::Vector2f{ 1.f, 0.f };
        auto trap = std::make_unique<CTrapProjectile>(
            &world, pos, common.Float("radius"), direction, initial_speed, data.Float("damage"),
            common.Float("health", 1.f), data.Float("lifetime"), common.Float("mass"),
            data.Float("deceleration_time"), rarity, owner);
        trap->MarkExpensive(expensive);
        RestoreProjectile(*trap, data);
        trap->AllowSkipTick() = false;
        trap->m_damage = data.Float("damage");
        trap->m_lifetime = data.Float("lifetime");
        trap->m_age = data.Float("age");
        trap->m_initial_velocity = initial_velocity;
        trap->m_move_age = data.Float("move_age");
        trap->m_deceleration_time = data.Float("deceleration_time");
        entity = std::move(trap);
    } else if (kind == "pollen_projectile")
    {
        auto pollen = std::make_unique<CPollenProjectile>(&world, pos, common.Float("radius"), data.Float("damage"),
                                                          common.Float("health", 1.f), data.Float("lifetime"),
                                                          common.Float("mass"), owner);
        RestoreProjectile(*pollen, data);
        pollen->AllowSkipTick() = false;
        pollen->m_damage = data.Float("damage");
        pollen->m_lifetime = data.Float("lifetime");
        pollen->m_age = data.Float("age");
        pollen->m_decay_base_health = data.Float("decay_base_health", common.Float("health", 1.f));
        entity = std::move(pollen);
    }

    if (!entity)
    {
        error = "Failed to construct dependent entity kind " + kind;
        return false;
    }
    RestoreEntityCommon(*entity, common);
    CEntity* inserted = world.InsertEntityWithIdentity(std::move(entity), id, generation);
    if (!inserted)
    {
        error = "Failed to insert restored dependent entity ID " + std::to_string(id);
        return false;
    }

    if ((kind == "petal" && data.Bool("linked_to_slot")) || legacy_ghost_petal)
    {
        auto* petal = static_cast<CPetal*>(inserted);
        auto* flower = dynamic_cast<CFlower*>(petal->GetOwner());
        if (!flower || petal->m_slot_index < 0 || petal->m_slot_index >= static_cast<int>(flower->GetSlots().size()))
        {
            error = "Restored petal has an invalid owner slot";
            return false;
        }
        CPetalSlot& slot = flower->GetSlots()[petal->m_slot_index];
        if (petal->m_copy_index < 0) return true;
        const size_t copy_index = static_cast<size_t>(petal->m_copy_index);
        if (copy_index >= max_snapshot_array_entries)
        {
            error = "Restored petal copy index exceeds the restore limit";
            return false;
        }
        if (copy_index >= slot.m_p_petals.size())
        {
            error = "Restored petal copy index is outside the registered slot layout";
            return false;
        }
        if (slot.m_p_petals[copy_index] && slot.m_p_petals[copy_index] != petal)
        {
            error = "Multiple restored petals claim the same slot copy";
            return false;
        }
        slot.m_p_petals[copy_index] = petal;
        if (legacy_ghost_petal)
        {
            slot.m_reload_timers[copy_index] = slot.m_reload_durations[copy_index] = 0.f;
            slot.m_bonus_active[copy_index] = true;
            slot.RefreshPetalState(flower);
        }
    }
    return true;
}

} // namespace hot_reload_snapshot_detail
