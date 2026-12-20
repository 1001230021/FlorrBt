#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
CJsonOwner CaptureProgressScope(const CPlayer& player, std::string& error, bool npc_inventory)
{
    SPlayerAccount state;
    if (!CAccountDataStore::CaptureSandboxAccount(npc_inventory ? player.GetInventoryAccountName() : player.GetProgressAccountName(), state))
    { error = "Missing isolated progress for " + player.GetAccountName(); return {}; }
    auto result = MakeJsonObject(); CSnapshotWriter writer(result.get());
    const auto world = npc_inventory && player.GetWorld()
        ? SWorldHandle{player.GetWorld()->GetId(), player.GetWorld()->GetInstanceGeneration()} : player.ProgressWorld();
    writer.Field("world_id", world.id);
    writer.Field("scope_key", npc_inventory ? player.GetInventoryAccountName() : player.GetProgressAccountName());
    writer.UInt64("world_generation", world.generation);
    writer.Field("level", state.level); writer.Int64("exp", state.exp);
    writer.Field("talent_points", state.talent_points);
    const auto economy_text = EconomyStateJson(state.economy);
    CJsonOwner economy(json_loads(economy_text.c_str(), JSON_REJECT_DUPLICATES, nullptr));
    if (!economy) { error = "Cannot capture progress request ledger"; return {}; }
    writer.Node("economy", economy.release());
    auto items = [&](const char* key, const std::vector<SInventoryItem>& values) {
        auto array = MakeJsonArray();
        for (const auto& value : values)
            AppendJson(array.get(), json_pack("[i,i,I]", int(value.petal_type), int(value.rarity), static_cast<json_int_t>(value.count)));
        writer.Node(key, array.release());
    };
    items("inventory", state.inventory); items("slots", state.slots); items("secondary_slots", state.secondary_slots);
    auto talents = MakeJsonArray();
    for (const auto& talent : state.talents)
        AppendJson(talents.get(), json_pack("[i,i,i]", int(talent.id), int(talent.rarity), talent.rank));
    writer.Node("talents", talents.release());
    auto codex = MakeJsonArray();
    for (const auto& entry : state.codex)
        AppendJson(codex.get(), json_pack("[i,i,I]", int(entry.mob_type), int(entry.rarity), static_cast<json_int_t>(entry.count)));
    writer.Node("codex", codex.release());
    return result;
}

bool RestoreProgressScope(CPlayer& player, CGameWorld* world, const CSnapshotReader& reader, std::string& error,
                           bool npc_inventory)
{
    const SWorldHandle scope{reader.UInt32("world_id"), reader.UInt64("world_generation")};
    CGameWorld* scope_world = world;
    if (!npc_inventory && world && world->GameContext())
        scope_world = world->GameContext()->Worlds().AffiliationWorld(*world);
    if (!reader.IsValid() || !scope_world || scope != SWorldHandle{scope_world->GetId(), scope_world->GetInstanceGeneration()})
    { error = "Invalid isolated progress world identity"; return false; }
    SPlayerAccount state;
    state.level = reader.Int("level", -1); state.exp = reader.Int64("exp", -1);
    state.talent_points = reader.Int("talent_points", -1);
    if (const auto* economy = reader.Node("economy"))
    {
        std::unique_ptr<char, decltype(&std::free)> text(json_dumps(economy, JSON_COMPACT), &std::free);
        const auto value = text ? CJsonValue::Parse(text.get(), &error) : std::optional<CJsonValue>{};
        if (!value || !ReadEconomyState(&*value, state.economy, &error)) return false;
    }
    if (state.level < 1 || state.exp < 0 || state.talent_points < 0)
    { error = "Invalid isolated progress values"; return false; }
    auto triples = [&](const char* key, size_t limit, auto accept) {
        const auto* values = reader.Node(key);
        if (!json_is_array(values) || json_array_size(values) > limit) return false;
        for (size_t i = 0; i < json_array_size(values); ++i)
        {
            const auto* value = json_array_get(values, i);
            if (!json_is_array(value) || json_array_size(value) != 3) return false;
            for (size_t n = 0; n < 3; ++n) if (!json_is_integer(json_array_get(value, n))) return false;
            if (!accept(json_integer_value(json_array_get(value, 0)), json_integer_value(json_array_get(value, 1)),
                        json_integer_value(json_array_get(value, 2)))) return false;
        }
        return true;
    };
    auto items = [&](const char* key, std::vector<SInventoryItem>& output, bool slots) {
        return triples(key, slots ? max_snapshot_slots : 65536, [&](json_int_t type, json_int_t rarity, json_int_t count) {
            if (slots && type == 0 && rarity == 0 && count == 0) { output.push_back({}); return true; }
            if (type <= 0 || type > UINT8_MAX || rarity <= 0 || rarity > UINT8_MAX ||
                !IsKnownPetalTypeId(int(type)) || !IsKnownRarity(static_cast<ERarity>(rarity)) ||
                count < 0 || count > max_inventory_item_count) return false;
            output.push_back({std::uint8_t(type), std::uint8_t(rarity), std::uint32_t(count)}); return true;
        });
    };
    if (!items("inventory", state.inventory, false) || !items("slots", state.slots, true) ||
        !items("secondary_slots", state.secondary_slots, true) ||
        !triples("talents", 4096, [&](json_int_t id, json_int_t rarity, json_int_t rank) {
            if (id < 0 || id > UINT8_MAX || rarity < 0 || rarity > UINT8_MAX || rank < 0 || rank > INT_MAX ||
                !FindBuiltinTalent(static_cast<ETalentId>(id), static_cast<ERarity>(rarity), int(rank))) return false;
            state.talents.push_back({static_cast<ETalentId>(id), static_cast<ERarity>(rarity), int(rank)}); return true;
        }) || !triples("codex", 65536, [&](json_int_t type, json_int_t rarity, json_int_t count) {
            if (type <= 0 || type > UINT8_MAX || rarity <= 0 || rarity > UINT8_MAX || count < 0 || count > UINT32_MAX ||
                !IsKnownMobTypeId(int(type)) || !IsKnownRarity(static_cast<ERarity>(rarity))) return false;
            state.codex.push_back({std::uint8_t(type), std::uint8_t(rarity), std::uint32_t(count)}); return true;
        }))
    { error = "Invalid isolated inventory/talent/codex state"; return false; }
    if (npc_inventory)
    {
        if (const auto* ghost = dynamic_cast<const CGhostFlower*>(player.GetEntity()); ghost && ghost->NeedsLegacyInventoryMigration())
        {
            if (!state.slots.empty()) { error = "Legacy Ghost inventory unexpectedly contains an equipment layout"; return false; }
            for (const auto& slot : ghost->GetSlots())
                state.slots.push_back({static_cast<uint8_t>(slot.m_p_proto->m_type), static_cast<uint8_t>(slot.m_stored_rarity), 1});
        }
        return player.RestoreNpcInventory(state, reader.String("scope_key"));
    }
    return player.RestoreIsolatedProgress(scope, state, reader.String("scope_key"));
}

CJsonOwner CapturePlayers(CServer& server, std::string& error)
{
    CJsonOwner players = MakeJsonArray();
    INetworkModule* network = server.GetNetworkModule();
    if (!network) return players;

    for (const auto& player_ptr : network->GetPlayers())
    {
        const CPlayer* player = player_ptr.get();
        if (!player || !player->IsAuthenticated() || player->GetAccountName().empty()) continue;
        CJsonOwner value = MakeJsonObject();
        CSnapshotWriter writer(value.get());
        writer.Field("player_id", player->GetId());
        writer.UInt64("session_generation", player->SessionGeneration());
        writer.Field("auth_device_id", player->RecoveryDeviceId());
        writer.UInt64("npc_inventory_epoch", player->NpcInventoryEpoch());
        writer.Field("name", player->GetName());
        writer.Field("account_name", player->GetAccountName());
        if (player->HasNpcInventory() && player->GetEntity())
        {
            auto inventory = CaptureProgressScope(*player, error, true);
            if (!inventory) return {};
            writer.Node("npc_inventory", inventory.release());
        }
        if (player->HasIsolatedProgress())
        {
            auto progress = CaptureProgressScope(*player, error);
            if (!progress) return {};
            writer.Node("isolated_progress", progress.release());
        }
        writer.Field("remote_address", player->GetRemoteAddress());
        const auto timer_steady_now = SFrameTime::steady_clock::now();
        writer.Int64("timers_captured_utc_ms", SUtcDeadline::UnixMilliseconds(SFrameTime::utc_clock::now()));
        writer.Field("mute_timer", player->GetMuteTimer(timer_steady_now));
        writer.Field("report_disabled", player->IsReportDisabled());
        writer.Field("invalid_report_count", player->GetInvalidReportCount());
        writer.Field("second_chance_cooldown", player->GetSecondChanceCooldown());
        writer.Field("world_stay_id", player->WorldStayScope().id);
        writer.UInt64("world_stay_generation", player->WorldStayScope().generation);
        writer.Field("world_stay_seconds", player->WorldStayRemaining(timer_steady_now));
        writer.Field("use_new_player_spawn", player->GetUseNewPlayerSpawn());
        writer.Field("talent_points", player->GetTalentPoints());
        writer.Field("in_start_menu", player->IsInStartMenu());
        writer.Field("menu_resume_world_id", player->MenuResumeWorld().id);
        writer.UInt64("menu_resume_world_generation", player->MenuResumeWorld().generation);
        writer.Field("menu_resume_after_death", player->MenuResumeAfterDeath());
        if (const auto& state = player->MenuResumeDetachment())
        {
            writer.Field("menu_body_plane", static_cast<int>(player->MenuResumePlane()));
            writer.Field("menu_body_detachment", state->value);
            writer.Field("menu_body_phase", static_cast<int>(state->phase));
            writer.Field("menu_body_lock", state->lock_remaining);
            writer.Field("menu_body_deferred_delta", state->deferred_delta);
            writer.Field("menu_body_lock_slot", state->lock_slot);
            writer.UInt64("menu_body_lock_slot_epoch", state->lock_slot_epoch);
            writer.Field("menu_body_lock_rarity", state->lock_rarity);
        }

        CEntity* entity = player->GetEntity();
        const SEntityHandle entity_ref = entity ? entity->GetHandle() : SEntityHandle{};
        writer.Field("world_id", entity_ref.world_id);
        writer.UInt64("world_instance_generation", entity_ref.world_instance_generation);
        writer.Field("entity_id", entity_ref.id);
        writer.UInt64("entity_generation", entity_ref.generation);

        CJsonOwner checkpoints = MakeJsonArray();
        for (const SPlayerCheckpointEntry& checkpoint : player->m_cp_stack)
        {
            CJsonOwner checkpoint_value = MakeJsonObject();
            CSnapshotWriter checkpoint_writer(checkpoint_value.get());
            checkpoint_writer.Field("checkpoint_id", checkpoint.checkpoint_id);
            checkpoint_writer.Field("level", checkpoint.level);
            checkpoint_writer.Field("count", static_cast<int>(checkpoint.count));
            AppendJson(checkpoints.get(), checkpoint_value.release());
        }
        writer.Node("checkpoints", checkpoints.release());
        writer.Field("checkpoint_phase", static_cast<int>(player->m_cp_check_phase));
        AppendJson(players.get(), value.release());
    }
    return players;
}

bool RestorePlayers(CServer& server, const json_t* data, std::uint32_t version, ESnapshotRestorePhase phase,
                    std::string& error)
{
    if (version < 1 || version > 3)
    {
        error = "Unsupported players section version " + std::to_string(version);
        return false;
    }
    if (!json_is_array(data))
    {
        error = "Players section is not an array";
        return false;
    }
    INetworkModule* network = server.GetNetworkModule();
    if (!network)
    {
        error = "Network module is unavailable while restoring players";
        return false;
    }

    if (phase == ESnapshotRestorePhase::CreateObjects)
    {
        network->ClearPlayersForRestore();
        if (!CheckSnapshotArrayLimit(data, max_snapshot_players, "Player list", error)) return false;
        const size_t count = json_array_size(data);
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader reader(json_array_get(data, i));
            if (!reader.IsValid())
            {
                error = "Player snapshot entry is not an object";
                return false;
            }
            const std::uint32_t player_id = reader.UInt32("player_id");
            const std::string account_name = reader.String("account_name");
            if (account_name.starts_with("@sandbox:"))
            { error = "Legacy sandbox snapshot has no recoverable login identity/progress; exit sandbox before upgrading"; return false; }
            if (player_id == 0 || player_id >= static_cast<std::uint32_t>(std::numeric_limits<int>::max()) ||
                account_name.empty())
            {
                error = "Player snapshot has an invalid identity";
                return false;
            }

            sf::TcpSocket socket;
            auto player = std::make_unique<CPlayer>(std::move(socket), player_id, reader.String("name", account_name));
            if (reader.Has("session_generation") && !player->RestoreSessionGeneration(reader.UInt64("session_generation")))
            { error = "Invalid player session generation"; return false; }
            player->Authenticate(account_name);
            double timer_restore_elapsed = 0.0;
            if (reader.Has("timers_captured_utc_ms"))
            {
                const auto captured = reader.Int64("timers_captured_utc_ms", -1);
                if (!json_is_string(reader.Node("timers_captured_utc_ms")) || captured <= 0)
                { error = "Invalid player timer capture timestamp"; return false; }
                timer_restore_elapsed = std::max(0.0, static_cast<double>(
                    static_cast<long double>(SUtcDeadline::UnixMilliseconds(SFrameTime::utc_clock::now())) - captured) / 1000.0);
            }
            player->RestrictWorldStay({reader.UInt32("world_stay_id"), reader.UInt64("world_stay_generation")},
                                      AdvanceRemainingSeconds(reader.Float("world_stay_seconds"), timer_restore_elapsed));
            const auto auth_device_id = reader.String("auth_device_id");
            if (!auth_device_id.empty() && (auth_device_id.size() != 32 ||
                !std::all_of(auth_device_id.begin(), auth_device_id.end(), [](char c) {
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                }))) { error = "Invalid player recovery device identity"; return false; }
            player->SetRecoveryDeviceId(auth_device_id);
            if (!player->RestoreNpcInventoryEpoch(reader.UInt64("npc_inventory_epoch")))
            { error = "Invalid NPC inventory epoch"; return false; }

            CGameWorld* world = server.FindWorldById(reader.UInt32("world_id"));
            SEntityHandle entity_ref;
            entity_ref.id = reader.Int("entity_id", -1);
            entity_ref.generation = reader.UInt64("entity_generation");
            entity_ref.world_id = reader.UInt32("world_id");
            entity_ref.world_instance_generation = reader.UInt64("world_instance_generation");
            CEntity* entity = world ? world->ResolveEntity(entity_ref) : nullptr;
            if (!entity && world && !entity_ref.IsValid() && entity_ref.id >= 0 &&
                !(reader.Has("world_id") && reader.Has("world_instance_generation")))
                entity = world->GetEntity(entity_ref.id);
            if (reader.Int("entity_id", -1) >= 0 && !entity)
            {
                error = "Player " + account_name + " references a missing controlled entity";
                return false;
            }
            player->BindRestoredEntity(entity);
            // 旧快照没有菜单字段：无身体的账号会话仍留在菜单，
            // 已恢复存活身体或尸体的会话则维持游戏状态。
            const bool in_menu = reader.Bool("in_start_menu", entity == nullptr);
            const bool after_death = reader.Bool("menu_resume_after_death");
            const SWorldHandle resume{
                reader.Has("menu_resume_world_id") ? reader.UInt32("menu_resume_world_id", UINT32_MAX) : 0,
                reader.Has("menu_resume_world_generation") ? reader.UInt64("menu_resume_world_generation", UINT64_MAX) : 0};
            if ((reader.Has("in_start_menu") && !json_is_boolean(reader.Node("in_start_menu"))) ||
                (reader.Has("menu_resume_after_death") && !json_is_boolean(reader.Node("menu_resume_after_death"))) ||
                resume.id == UINT32_MAX || resume.generation == UINT64_MAX ||
                (!resume.generation && (resume.id || after_death)) ||
                !player->RestoreStartMenuState(in_menu, resume, after_death))
            { error = "Invalid player start menu state"; return false; }
            if (reader.Has("menu_body_detachment"))
            {
                const int plane = reader.Int("menu_body_plane", -1), phase = reader.Int("menu_body_phase", -1);
                SDetachmentState menu_state;
                menu_state.value = reader.Float("menu_body_detachment");
                menu_state.phase = static_cast<EDetachmentPhase>(phase);
                menu_state.lock_remaining = reader.Float("menu_body_lock");
                menu_state.deferred_delta = reader.Double("menu_body_deferred_delta", 0.0);
                menu_state.lock_slot = reader.Int("menu_body_lock_slot", -1);
                menu_state.lock_slot_epoch = reader.UInt64("menu_body_lock_slot_epoch");
                menu_state.lock_rarity = static_cast<std::uint8_t>(reader.UInt32("menu_body_lock_rarity", 0));
                if (plane < 0 || plane > 1 || phase < 0 || phase > 1 ||
                    !player->RestoreMenuBodyState(static_cast<EWorldPlane>(plane), menu_state))
                { error = "Invalid start menu body state"; return false; }
            }
            if (in_menu && reader.Has("npc_inventory"))
            { error = "Start menu player cannot retain NPC inventory"; return false; }
            if (in_menu)
            {
                // 世界编号可能复用，必须连同代数校验，
                // 防止热重载后把旧检查点或沙盒进度套到替代世界。
                world = resume.generation ? server.FindWorldById(resume.id) : nullptr;
                if (resume.generation && (!world || world->GetInstanceGeneration() != resume.generation))
                { error = "Invalid start menu resume world identity"; return false; }
            }
            if (reader.Has("isolated_progress") &&
                !RestoreProgressScope(*player, world, CSnapshotReader(reader.Node("isolated_progress")), error)) return false;
            if (reader.Has("npc_inventory") &&
                !RestoreProgressScope(*player, world, CSnapshotReader(reader.Node("npc_inventory")), error, true)) return false;
            if (!reader.Has("npc_inventory") && !player->EnsureNpcInventory(error)) return false;
            player->LoadSavedTalents(false);
            player->LoadCodex(CAccountDataStore::GetCodex(player->GetProgressAccountName()));
            player->RestoreTalentPoints(std::max(0, reader.Int("talent_points", player->GetTalentPoints())));
            player->RestoreDisconnectedSession(
                reader.String("remote_address"), game_config::timeout_protection_seconds,
                AdvanceRemainingSeconds(reader.Float("mute_timer"), timer_restore_elapsed),
                reader.Bool("report_disabled"), reader.Int("invalid_report_count"),
                reader.Float("second_chance_cooldown"), reader.Bool("use_new_player_spawn"));

            player->m_cp_stack.clear();
            if (const json_t* checkpoints = reader.Node("checkpoints"); json_is_array(checkpoints))
            {
                if (!CheckSnapshotArrayLimit(checkpoints, max_snapshot_checkpoints, "Player checkpoint list", error))
                    return false;
                const size_t checkpoint_count = json_array_size(checkpoints);
                player->m_cp_stack.reserve(checkpoint_count);
                for (size_t checkpoint_index = 0; checkpoint_index < checkpoint_count; ++checkpoint_index)
                {
                    CSnapshotReader checkpoint(json_array_get(checkpoints, checkpoint_index));
                    player->m_cp_stack.push_back(
                        { checkpoint.UInt32("checkpoint_id"), checkpoint.Int("level"),
                          static_cast<std::uint8_t>(std::clamp(checkpoint.Int("count", 3), 0, 255)) });
                }
            }
            player->m_cp_check_phase =
                static_cast<std::uint8_t>(std::clamp(reader.Int("checkpoint_phase"), 0, 255));
            if (!network->InsertRestoredPlayer(std::move(player)))
            {
                error = "Failed to restore player ID " + std::to_string(player_id);
                return false;
            }
        }
        return true;
    }

    if (phase == ESnapshotRestorePhase::RestoreState)
    {
        for (size_t i = 0; i < json_array_size(data); ++i)
        {
            CSnapshotReader saved(json_array_get(data, i));
            auto* player = network->FindPlayerById(saved.UInt32("player_id"));
            if (!player) { error = "Missing player while restoring progress policy"; return false; }
            auto* entity = player->GetEntity();
            auto* world = entity ? entity->GameWorld() : nullptr;
            if (player->IsInStartMenu() && player->MenuResumeWorld().generation)
            {
                const auto resume = player->MenuResumeWorld();
                world = server.FindWorldById(resume.id);
                if (!world || world->GetInstanceGeneration() != resume.generation)
                { error = "Invalid start menu resume world identity"; return false; }
            }
            auto* scope_world = world && world->GameContext() ? world->GameContext()->Worlds().AffiliationWorld(*world) : world;
            const bool isolated = scope_world && scope_world->GetController() && scope_world->GetController()->UsesIsolatedProgress();
            if (player->HasIsolatedProgress() != isolated)
            {
                if (!saved.Bool("legacy_progress_scope") || !isolated || !player->SynchronizeGameplayScope(*world))
                { error = "Player progress scope disagrees with world policy"; return false; }
            }
        }
        return true;
    }

    if (phase == ESnapshotRestorePhase::RebuildDerivedData)
    {
        network->FinalizePlayerRestore();
        for (const auto& player : network->GetPlayers())
            if (player && !player->IsConnected()) player->ResetControlledMob();
        return true;
    }

    if (phase == ESnapshotRestorePhase::Validate)
    {
        if (!CheckSnapshotArrayLimit(data, max_snapshot_players, "Player list", error)) return false;
        const size_t count = json_array_size(data);
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader reader(json_array_get(data, i));
            if (!reader.IsValid())
            {
                error = "Player snapshot entry is not an object";
                return false;
            }
            CPlayer* player = network->FindPlayerById(reader.UInt32("player_id"));
            if (!player || player->GetAccountName() != reader.String("account_name"))
            {
                error = "Player restore validation failed";
                return false;
            }
        }
    }
    return true;
}

bool MigratePlayers(std::uint32_t version, json_t* data, std::string& error)
{
    if ((version != 1 && version != 2) || !json_is_array(data) || json_array_size(data) > max_snapshot_players)
    { error = "Unsupported legacy player snapshot"; return false; }
    for (size_t i = 0; i < json_array_size(data); ++i)
    {
        json_t* player = json_array_get(data, i);
        CSnapshotReader saved(player);
        if (!saved.IsValid() || saved.String("account_name").starts_with("@sandbox:"))
        { error = "Legacy sandbox snapshot has no recoverable login identity/progress; exit sandbox before upgrading"; return false; }
        // 只有 v1 缺少显式进度作用域；v2 迁移不能擅自补建
        // 缺失的沙盒账号，否则会掩盖快照损坏。
        if (version == 1) json_object_set_new(player, "legacy_progress_scope", json_true());
    }
    return true;
}

} // namespace hot_reload_snapshot_detail
