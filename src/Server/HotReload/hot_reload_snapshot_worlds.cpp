#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
CJsonOwner CaptureWorldController(const IGameController* controller)
{
    if (!controller) return {};
    CJsonOwner result = MakeJsonObject();
    CSnapshotWriter writer(result.get());
    writer.Field("type", controller->SnapshotKey());
    writer.Field("version", controller->SnapshotVersion());
    CJsonOwner data = MakeJsonObject();
    CSnapshotWriter data_writer(data.get());
    controller->CaptureSnapshot(data_writer);
    writer.Node("data", data.release());
    return result;
}

bool RestoreWorldController(CGameWorld& world, const json_t* value, std::string& error)
{
    if (!value || json_is_null(value))
    {
        const auto installed = world.SetController(nullptr, false);
        if (!installed) error = installed.error;
        return static_cast<bool>(installed);
    }

    CSnapshotReader reader(value);
    const std::string key = reader.String("type");
    if (key.empty())
    {
        error = "World controller snapshot is missing its stable type key";
        return false;
    }

    IGameController* controller = world.GetController();
    if (!controller || !controller->CanRestoreSnapshotKey(key))
    {
        std::unique_ptr<IGameController> replacement = CreateWorldController(key);
        if (!replacement)
        {
            error = "No world controller factory registered for " + key;
            return false;
        }
        const auto installed = world.SetController(std::move(replacement), false);
        if (!installed) { error = installed.error; return false; }
        controller = world.GetController();
    }
    CSnapshotReader data(reader.Node("data"));
    if (!data.IsValid())
    {
        error = "World controller " + key + " has invalid data";
        return false;
    }
    if (!controller->RestoreSnapshot(data, reader.UInt32("version", 1), error)) return false;
    // 兼容旧控制器内的队伍数据；新格式在控制器和玩家之后恢复扩展分节。
    if (data.Has("squads") && world.GameContext())
        return world.GameContext()->Extensions().RestoreLegacySquads(world, data, error);
    return true;
}

CJsonOwner CaptureWorlds(CServer& server, std::string& error)
{
    CJsonOwner worlds = MakeJsonArray();
    for (CGameWorld* world : server.GetWorlds())
    {
        if (!world) continue;
        if (world->IsRecovering()) { error = "房间正在恢复，不能保存不完整快照"; return {}; }
        CJsonOwner world_value = MakeJsonObject();
        CSnapshotWriter writer(world_value.get());
        writer.Field("world_id", world->GetId());
        writer.Field("map_path", world->GetMapPath());
        auto terrain = MakeJsonObject(); CSnapshotWriter terrain_writer(terrain.get());
        world->Terrain().CaptureSnapshot(terrain_writer);
        writer.Node("terrain", terrain.release());
        writer.UInt64("next_entity_generation", world->NextEntityGeneration());
        writer.Field("pallid_enabled", world->PallidEnabled());
        for (const EWorldPlane plane : {EWorldPlane::Material, EWorldPlane::Pallid})
        {
            const auto& environment = world->DetachmentEnvironment(plane);
            const std::string prefix = plane == EWorldPlane::Material ? "material" : "pallid";
            writer.Field(prefix + "_detachment_equilibrium", environment.equilibrium);
            writer.Field(prefix + "_detachment_tau", environment.time_constant);
        }
        CJsonOwner detachment_field = CaptureDetachmentField(world->DetachmentField(), error);
        if (!detachment_field) return {};
        writer.Node("detachment_field", detachment_field.release());
        CJsonOwner config = MakeJsonObject(); CSnapshotWriter settings(config.get());
        settings.Field("squads", world->ExtensionConfig().squads);
        settings.Field("weather_visuals", world->ExtensionConfig().weather_visuals);
        settings.Field("weather_spawns", world->ExtensionConfig().weather_spawns);
        settings.Field("room_config", world->ExtensionConfig().room_config);
        auto features = MakeJsonArray();
        for (const auto& rule : world->ExtensionConfig().features)
        {
            auto value = MakeJsonObject(); CSnapshotWriter feature(value.get());
            feature.Field("key", rule.key); feature.Field("visible", rule.visible); feature.Field("access", int(rule.access));
            AppendJson(features.get(), value.release());
        }
        settings.Node("features", features.release());
        writer.Node("extension_config", config.release());
        CJsonOwner controller = CaptureWorldController(world->GetController());
        writer.Node("controller", controller ? controller.release() : json_null());

        std::vector<CEntity*> entities = world->GetAllEntities();
        std::sort(entities.begin(), entities.end(), [](const CEntity* lhs, const CEntity* rhs) {
            return lhs && rhs ? lhs->Id() < rhs->Id() : lhs != nullptr;
        });
        CJsonOwner entity_values = MakeJsonArray();
        std::uint32_t ephemeral_count = 0;
        for (const CEntity* entity : entities)
        {
            if (!entity || entity->IsMarkedForDes()) continue;
            bool ephemeral = false;
            CJsonOwner entity_value = CaptureEntity(*entity, ephemeral, error);
            if (ephemeral)
            {
                ++ephemeral_count;
                continue;
            }
            if (!entity_value) return {};
            AppendJson(entity_values.get(), entity_value.release());
        }
        writer.Field("ephemeral_entities_rebuilt", ephemeral_count);
        writer.Node("entities", entity_values.release());
        AppendJson(worlds.get(), world_value.release());
    }
    return worlds;
}

bool RestoreMobState(CServer& server, CGameWorld& world, const json_t* record, std::string& error)
{
    int id = -1;
    std::uint64_t generation = 0;
    if (!ReadEntityIdentity(record, id, generation, error)) return false;
    auto* mob = dynamic_cast<CMobBase*>(world.GetEntity(id, generation));
    if (!mob)
    {
        error = "Restored mob ID " + std::to_string(id) + " is missing";
        return false;
    }

    CSnapshotReader record_reader(record);
    CSnapshotReader data(record_reader.Node("data"));
    if (!RestoreController(*mob, data.Node("controller"), error)) return false;
    std::unique_ptr<IController> suspended;
    if (const auto* saved = data.Node("suspended_controller"); saved && !json_is_null(saved))
    {
        CSnapshotReader saved_controller(saved);
        auto key = saved_controller.String("type");
        if (mob->GetMobType() == EMobType::FireflyLarva && key == "controller.melee") key = "controller.firefly_larva";
        if (mob->GetMobType() == EMobType::Ghost && key == "controller.expansion") key = "controller.ghost";
        suspended = CreateController(key);
        CSnapshotReader saved_data(saved_controller.Node("data"));
        if (!suspended || !saved_data.IsValid() || suspended->IsPlayerControlled())
        { error = "Invalid suspended controller " + key; return false; }
        if (!suspended->RestoreSnapshot(saved_data, saved_controller.UInt32("version", 1), error)) return false;
    }
    std::unique_ptr<SControlEquipment> equipment;
    if (const auto* saved = data.Node("control_return_equipment"))
    {
        CSnapshotReader original(saved); const auto* slots = original.Node("slots");
        const int capacity = original.Int("capacity", -1);
        if (!dynamic_cast<CFlower*>(mob) || dynamic_cast<CPlayerFlower*>(mob) ||
            capacity < 0 || capacity > static_cast<int>(max_snapshot_slots) || !json_is_array(slots) || json_array_size(slots) > static_cast<size_t>(capacity))
        { error = "Invalid NPC equipment restore layout"; return false; }
        equipment = std::make_unique<SControlEquipment>(); equipment->capacity = capacity;
        for (size_t i = 0; i < json_array_size(slots); ++i)
        {
            const auto* slot = json_array_get(slots, i);
            if (!json_is_array(slot) || json_array_size(slot) != 4 || !json_is_integer(json_array_get(slot, 0)) ||
                !json_is_integer(json_array_get(slot, 1)) || !json_is_boolean(json_array_get(slot, 2)) || !json_is_boolean(json_array_get(slot, 3)))
            { error = "Invalid NPC equipment slot"; return false; }
            const auto type = json_integer_value(json_array_get(slot, 0)), rarity = json_integer_value(json_array_get(slot, 1));
            if (type < 0 || type > UINT8_MAX || rarity < 0 || rarity > UINT8_MAX ||
                (type && (!IsKnownPetalTypeId(static_cast<int>(type)) || !IsKnownRarity(static_cast<ERarity>(rarity)))))
            { error = "Unknown NPC equipment definition"; return false; }
            equipment->slots.push_back({static_cast<uint8_t>(type), static_cast<uint8_t>(rarity),
                json_is_true(json_array_get(slot, 2)), json_is_true(json_array_get(slot, 3))});
        }
    }
    else if (data.Bool("player_control_lease")) equipment = mob->CaptureControlEquipment();
    if (!mob->RestorePlayerControlLease(data.Bool("player_control_lease"), data.Int("control_return_team"),
                                       std::move(suspended), error, std::move(equipment))) return false;
    CSnapshotReader runtime(data.Node("runtime"));
    if (!mob->RestoreRuntimeSnapshot(runtime, data.UInt32("runtime_version", 1), error))
    {
        error = "Mob " + std::string(GetMobTypeName(mob->GetMobType())) + " " + std::to_string(id) +
            " runtime " + std::to_string(data.UInt32("runtime_version", 1)) + "/" + std::to_string(mob->RuntimeSnapshotVersion()) + ": " + error;
        return false;
    }
    if (dynamic_cast<CTitanFlower*>(mob) && runtime.Has("forge_cooldown_timer"))
        server.MergeLegacyTitanForgeCooldownForRestore(runtime.Float("forge_cooldown_timer"));
    if (auto* hornet = dynamic_cast<IHornetMob*>(mob); hornet && !runtime.Has("special_actions"))
    {
        CSnapshotReader controller(data.Node("controller"));
        if (controller.String("type") == "controller.hornet_special" &&
            !hornet->RestoreSkillActions(CSnapshotReader(controller.Node("data")), controller.UInt32("version", 1), error))
            return false;
    }

    mob->ClearStatesForRestore();
    // 旧快照只保存生效后的阵营/限制值，先还原已知旧来源，再附加状态；新格式独立保存原始基线。
    const CSnapshotReader common(record_reader.Node("common"));
    if (!common.Has("base_team"))
        if (const auto* states = data.Node("states"); json_is_array(states))
            for (size_t i = 0; i < json_array_size(states); ++i)
            {
                const CSnapshotReader state(json_array_get(states, i));
                if (state.String("type") == "state.corruption")
                { mob->SetTeam(state.Int("original_team", mob->BaseTeam())); break; }
            }
    if (auto* flower = dynamic_cast<CFlower*>(mob))
    {
        const CSnapshotReader saved_flower(data.Node("flower"));
        const auto* slots = saved_flower.Node("slots");
        if (const auto* states = data.Node("states"); json_is_array(states))
            for (size_t i = 0; i < json_array_size(states); ++i)
            {
                const CSnapshotReader state(json_array_get(states, i));
                const int index = state.Int("slot_index", -1);
                if (state.String("type") != "state.ban_slot" || index < 0 || static_cast<size_t>(index) >= flower->GetSlots().size()) continue;
                if (!CSnapshotReader(json_array_get(slots, index)).Has("policy_banned"))
                {
                    const auto* controller = world.GetController();
                    flower->SetBanned(controller && controller->LocksPetalLoadout(), index);
                }
            }
    }
    if (const json_t* states = data.Node("states"); json_is_array(states))
    {
        if (!CheckSnapshotArrayLimit(states, max_snapshot_states, "Mob state list", error)) return false;
        const size_t count = json_array_size(states);
        for (size_t i = 0; i < count; ++i)
        {
            std::unique_ptr<CState> state = RestoreState(*mob, json_array_get(states, i), error);
            if (!state) return false;
            const bool legacy_rule = dynamic_cast<CNullificationState*>(state.get()) || dynamic_cast<CCorruptionState*>(state.get());
            state->SetRuleManaged(CSnapshotReader(json_array_get(states, i)).Bool("rule_managed", legacy_rule));
            mob->AddState(std::move(state));
        }
    }

    mob->GetDamageData().clear();
    INetworkModule* network = server.GetNetworkModule();
    if (const json_t* damage = data.Node("damage"); json_is_array(damage))
    {
        if (!CheckSnapshotArrayLimit(damage, max_snapshot_damage_entries, "Mob damage list", error)) return false;
        const size_t count = json_array_size(damage);
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader entry(json_array_get(damage, i));
            if (!entry.IsValid()) continue;
            std::string account = entry.String("account_name");
            if (!entry.Has("account_name"))
                if (CPlayer* player = network ? network->FindPlayerById(entry.UInt32("player_id")) : nullptr)
                    account = player->GetAccountName();
            if (account.empty()) continue;
            const float total_damage = std::clamp(entry.Float("total_damage"), 0.f, 1.e30f);
            const float reset_timer = std::clamp(entry.Float("reset_timer"), 0.f, 86400.f);
            mob->GetDamageData().push_back({ account, total_damage, reset_timer, entry.String("progress_account"),
                entry.String("inventory_account", entry.String("progress_account", account)) });
        }
    }
    return true;
}

bool MigrateWorlds(std::uint32_t version, json_t* data, std::string& error)
{
    if (version != 1 || !json_is_array(data) || json_array_size(data) > max_snapshot_worlds)
    { error = "无法迁移旧版世界快照"; return false; }
    // 旧地形字段在世界构造阶段迁入 CWorldTerrain，新写入使用世界级记录。
    return true;
}

bool RestoreWorlds(CServer& server, const json_t* data, std::uint32_t version, ESnapshotRestorePhase phase,
                   std::string& error)
{
    if (version != 2)
    {
        error = "Unsupported worlds section version " + std::to_string(version);
        return false;
    }
    if (!json_is_array(data))
    {
        error = "Worlds section is not an array";
        return false;
    }

    if (!CheckSnapshotArrayLimit(data, max_snapshot_worlds, "World list", error)) return false;
    const size_t world_count = json_array_size(data);
    std::unordered_set<std::uint32_t> seen_world_ids;
    seen_world_ids.reserve(world_count);
    for (size_t world_index = 0; world_index < world_count; ++world_index)
    {
        CSnapshotReader world_reader(json_array_get(data, world_index));
        if (!world_reader.IsValid())
        {
            error = "World snapshot entry is not an object";
            return false;
        }
        const std::uint32_t world_id = world_reader.UInt32("world_id");
        if (!seen_world_ids.insert(world_id).second)
        {
            error = "Snapshot contains duplicate world ID " + std::to_string(world_id);
            return false;
        }
        CGameWorld* world = server.FindWorldById(world_id);
        if (!world)
        {
            error = "Snapshot references an unavailable world";
            return false;
        }
        if (world->GetMapPath() != world_reader.String("map_path"))
        {
            error = "World " + std::to_string(world->GetId()) + " map changed from " +
                    world_reader.String("map_path") + " to " + world->GetMapPath();
            return false;
        }

        const json_t* entities = world_reader.Node("entities");
        if (!json_is_array(entities))
        {
            error = "World entity list is invalid";
            return false;
        }
        if (!CheckSnapshotArrayLimit(entities, max_snapshot_entities_per_world, "World entity list", error))
            return false;
        const size_t entity_count = json_array_size(entities);

        if (phase == ESnapshotRestorePhase::CreateObjects)
        {
            world->ClearEntitiesForRestore();
            if (!world->ReloadMapForRestore(error)) return false;
            if (world_reader.Has("terrain"))
            {
                CSnapshotReader terrain(world_reader.Node("terrain"));
                if (!terrain.IsValid() || !world->Terrain().RestoreSnapshot(terrain, terrain.UInt32("version", 1), error) ||
                    !world->Terrain().ResolveReferences(error)) return false;
            }
            else
            {
                // 旧存档将地形和墙板放在控制器内，恢复时迁入世界。
                CSnapshotReader old_controller(world_reader.Node("controller"));
                CSnapshotReader terrain(old_controller.Node("data"));
                if (terrain.Has("terrain_dirty") || terrain.Has("wall_width"))
                    if (!world->Terrain().RestoreSnapshot(terrain, 1, error) ||
                        !world->Terrain().ResolveReferences(error)) return false;
            }
            SWorldExtensionConfig config = map_declarations::ExtensionsForMap(world->GetMapPath());
            CSnapshotReader saved_controller(world_reader.Node("controller"));
            config.squads = saved_controller.String("type") != world_controller_keys::waiting;
            config.weather_spawns = saved_controller.String("type") == "world_controller.weather_diurnal_open";
            config.room_config = saved_controller.String("type") == world_controller_keys::waiting;
            if (world_reader.Has("extension_config"))
            {
                CSnapshotReader settings(world_reader.Node("extension_config"));
                if (!settings.IsValid()) { error = "Invalid world extension configuration"; return false; }
                // 旧快照没有 room_config 字段时沿用上面的控制器推断。
                const bool room_config = settings.Has("room_config") ? settings.Bool("room_config") : config.room_config;
                config = {settings.Bool("squads"), settings.Bool("weather_visuals"),
                          settings.Bool("weather_spawns"), room_config};
                if (const auto* features = settings.Node("features"))
                {
                    if (!json_is_array(features) || json_array_size(features) > 64) { error = "Invalid world feature rules"; return false; }
                    for (size_t i = 0; i < json_array_size(features); ++i)
                    {
                        CSnapshotReader feature(json_array_get(features, i));
                        const auto key = feature.String("key"); const auto access = feature.Int("access", -1);
                        if (key.empty() || key.size() > 64 || access < 0 || access > feature_access::all ||
                            std::any_of(config.features.begin(), config.features.end(), [&](const auto& rule) { return rule.key == key; }))
                        { error = "Invalid world feature policy"; return false; }
                        config.features.push_back({key, feature.Bool("visible", true), static_cast<uint8_t>(access)});
                    }
                }
            }
            // 即使恢复到同一世界，也重建作用域。
            if (world->GameContext())
                world->GameContext()->Extensions().DetachWorld({world->GetId(), world->GetInstanceGeneration()});
            world->SetPallidEnabled(world_reader.Bool("pallid_enabled", world->PallidEnabled()));
            for (const EWorldPlane plane : {EWorldPlane::Material})
            {
                const auto& current = world->DetachmentEnvironment(plane);
                const std::string prefix = plane == EWorldPlane::Material ? "material" : "pallid";
                if (!world->ConfigureDetachmentEnvironment(plane, {
                    world_reader.Float(prefix + "_detachment_equilibrium", current.equilibrium),
                    world_reader.Float(prefix + "_detachment_tau", current.time_constant)}))
                {
                    error = "World detachment environment is invalid";
                    return false;
                }
            }
            if (world_reader.Has("detachment_field"))
            {
                if (!RestoreDetachmentField(CSnapshotReader(world_reader.Node("detachment_field")),
                                            world->DetachmentField(), world, error))
                {
                    error = "World detachment field restore failed: " + error;
                    return false;
                }
            }
            else
            {
                // Legacy snapshots contain only scalar per-plane environments.
                // Start with an empty field at those ambient values.
                SDetachmentFieldSnapshot legacy_field;
                legacy_field.backgrounds = {
                    world->DetachmentEnvironment(EWorldPlane::Material).equilibrium,
                    world->DetachmentEnvironment(EWorldPlane::Pallid).equilibrium};
                if (!world->DetachmentField().RestoreSnapshot(legacy_field, error)) return false;
            }
            world->ConfigureExtensions(config);
            for (size_t i = 0; i < entity_count; ++i)
                if (!CreateIndependentEntity(*world, json_array_get(entities, i), error)) return false;
            continue;
        }

        if (phase == ESnapshotRestorePhase::RestoreState)
        {
            for (size_t i = 0; i < entity_count; ++i)
            {
                CSnapshotReader record(json_array_get(entities, i));
                if (record.String("kind") != "mob") continue;
                CSnapshotReader common(record.Node("common"));
                CEntity* entity = world->GetEntity(common.Int("id", -1), common.UInt64("generation"));
                if (auto* flower = dynamic_cast<CFlower*>(entity)) flower->RebuildFinalStats();
            }
            for (int stage = 0; stage <= 2; ++stage)
            {
                for (size_t i = 0; i < entity_count; ++i)
                {
                    const json_t* record = json_array_get(entities, i);
                    CSnapshotReader record_reader(record);
                    if (DependentEntityRestoreStage(record_reader.String("kind")) != stage) continue;
                    if (!CreateDependentEntity(*world, record, error)) return false;
                }
            }
            for (size_t i = 0; i < entity_count; ++i)
            {
                CSnapshotReader record(json_array_get(entities, i));
                if (record.String("kind") == "mob" &&
                    !RestoreMobState(server, *world, json_array_get(entities, i), error))
                    return false;
            }
            for (size_t i = 0; i < entity_count; ++i)
            {
                CSnapshotReader record(json_array_get(entities, i));
                CSnapshotReader common(record.Node("common"));
                CEntity* entity = world->GetEntity(common.Int("id", -1), common.UInt64("generation"));
                if (!entity)
                {
                    error = "Entity disappeared while restoring state";
                    return false;
                }
                RestoreEntityCommon(*entity, common);
                const CSnapshotReader data(record.Node("data"));
                if (record.String("kind") == "missile" && data.Int("expansion_kind", -1) == static_cast<int>(EExpansionMissileKind::GhostPetal))
                    if (auto* petal = dynamic_cast<CPetal*>(entity); petal && dynamic_cast<CGhostFlower*>(petal->GetOwner()))
                    {
                        // 公共字段最后恢复；此处再换算旧模拟花瓣的耐久比例和新 Basic 的碰撞属性。
                        const auto* ghost = static_cast<CGhostFlower*>(petal->GetOwner());
                        const float previous_max = 5.f * std::pow(3.f, static_cast<float>(GetLevel(ghost->GetRarity()) - 1));
                        petal->Health() = petal->m_final_petal_stats.health * std::clamp(common.Float("health", previous_max) / previous_max, 0.f, 1.f);
                        petal->Radius() = petal->m_final_petal_stats.radius;
                        petal->Mass() = petal->m_final_petal_stats.mass;
                        petal->SetTeam(ghost->Team());
                    }
            }
            if (!RestoreWorldController(*world, world_reader.Node("controller"), error)) return false;
            continue;
        }

        if (phase == ESnapshotRestorePhase::ResolveReferences)
        {
            ResolveMultiSegmentReferences(*world);
            IGameController* controller = world->GetController();
            if (controller && !controller->ResolveReferences(*world, server, error))
            {
                if (error.empty())
                    error = "Failed to resolve world " + std::to_string(world->GetId()) + " controller references";
                return false;
            }
            continue;
        }

        if (phase == ESnapshotRestorePhase::RebuildDerivedData)
        {
            if (!world->RestoreNextEntityGeneration(world_reader.UInt64("next_entity_generation", world->NextEntityGeneration())))
            { error = "Invalid next entity generation"; return false; }
            world->FinalizeEntityRestore();
            world->ForEachEntity([](CEntity* entity) {
                auto* flower = dynamic_cast<CFlower*>(entity);
                if (!flower || flower->Detachment().HasDeferredLock()) return;
                for (int index = 0; index < static_cast<int>(flower->GetSlots().size()); ++index)
                    if (flower->TryActivatePhantomBandage(index)) break;
            });
            continue;
        }

        if (phase == ESnapshotRestorePhase::Validate)
        {
            for (size_t i = 0; i < entity_count; ++i)
            {
                int id = -1;
                std::uint64_t generation = 0;
                if (!ReadEntityIdentity(json_array_get(entities, i), id, generation, error)) return false;
                if (!world->GetEntity(id, generation))
                {
                    error = "Entity identity validation failed for ID " + std::to_string(id);
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace hot_reload_snapshot_detail
