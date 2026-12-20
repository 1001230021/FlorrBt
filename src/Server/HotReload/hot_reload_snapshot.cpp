#include "hot_reload_snapshot_internal.h"

using namespace hot_reload_snapshot_detail;

bool RegisterSnapshotSection(SSnapshotSectionCodec codec, std::string* error)
{
    if (codec.key.empty() || codec.version == 0 || (codec.write && !codec.capture) || !codec.restore)
    {
        if (error) *error = "Snapshot section codec is incomplete";
        return false;
    }
    std::lock_guard<std::mutex> lock(SectionCodecMutex());
    if (FindSectionCodec(codec.key))
    {
        if (error) *error = "Duplicate snapshot section codec: " + codec.key;
        return false;
    }
    SectionCodecs().push_back(std::move(codec));
    return true;
}

namespace hot_reload_snapshot_detail
{
TRewardFences CurrentRewardFences()
{
    TRewardFences fences;
    for (const auto& account : CAccountDataStore::SnapshotAccounts())
        if (account.server_rewards.last_sequence)
            fences.emplace(account.character.character_id, account.server_rewards.last_sequence);
    return fences;
}

CJsonOwner CaptureRewardFences()
{
    auto result = MakeJsonArray();
    for (const auto& [character, sequence] : CurrentRewardFences())
    {
        auto item = MakeJsonObject(); CSnapshotWriter writer(item.get());
        writer.Field("character", character); writer.UInt64("sequence", sequence);
        AppendJson(result.get(), item.release());
    }
    return result;
}

bool ValidateRewardFences(const CSnapshotReader& reader, std::string& error)
{
    TRewardFences saved;
    if (reader.Has("reward_fences"))
    {
        const auto* entries = reader.Node("reward_fences");
        if (!json_is_array(entries) || json_array_size(entries) > 1000000)
        { error = "Invalid snapshot reward fences"; return false; }
        for (std::size_t i = 0; i < json_array_size(entries); ++i)
        {
            const CSnapshotReader item(json_array_get(entries, i));
            const auto character = item.String("character");
            const auto sequence = item.UInt64("sequence");
            if (character.size() != 32 || !sequence || !saved.emplace(character, sequence).second)
            { error = "Invalid or duplicate snapshot reward fence"; return false; }
        }
    }
    if (saved != CurrentRewardFences())
    {
        error = "Snapshot reward state differs from durable accounts; stale world restoration would replay loot";
        return false;
    }
    return true;
}

} // namespace hot_reload_snapshot_detail

bool CHotReloadSnapshotService::Capture(CServer& server, const std::filesystem::path& path, std::string& error)
{
    EnsureBuiltinSections();
    error.clear();
    if (server.GetWorldModule() && server.GetWorldModule()->IsSimulationActive())
    { error = "Cannot capture an incomplete world simulation frame"; return false; }
    for (CGameWorld* world : server.GetWorlds())
        if (world && (world->IsTransitionActive() || world->IsTicking() || world->IsCombatEventActive()))
        { error = "Cannot capture a transition or simulation in progress"; return false; }
    for (CGameWorld* world : server.GetWorlds())
        if (world) world->FlushEntityRemovals();
    std::string account_error;
    if (!CAccountDataStore::Flush(&account_error))
    {
        error = "Failed to save accounts before hot reload: " + account_error;
        return false;
    }

    CJsonOwner root = MakeJsonObject();
    CSnapshotWriter writer(root.get());
    writer.Field("format", snapshot_magic);
    writer.Field("container_version", container_version);
    writer.Field("app_version", florrbt::version);
    writer.Field("writer_build", std::string(__DATE__) + " " + __TIME__);
    writer.UInt64("tick", server.GetTick());
    writer.Node("reward_fences", CaptureRewardFences().release());

    CJsonOwner sections = MakeJsonObject();
    for (const SSnapshotSectionCodec& codec : SectionCodecs())
    {
        if (!codec.write) continue;
        CJsonOwner data = codec.capture(server, error);
        if (!data)
        {
            if (error.empty()) error = "Failed to capture snapshot section " + codec.key;
            return false;
        }
        CJsonOwner section = MakeJsonObject();
        CSnapshotWriter section_writer(section.get());
        section_writer.Field("version", codec.version);
        section_writer.Field("required", codec.required || codec.key == "extensions");
        section_writer.Node("data", data.release());
        json_object_set_new(sections.get(), codec.key.c_str(), section.release());
    }
    writer.Node("sections", sections.release());
    return WriteJsonAtomically(path, root.get(), error);
}

bool CHotReloadSnapshotService::Restore(CServer& server, const std::filesystem::path& path, std::string& error)
{
    // 清空实体/玩家前保存回滚快照；回滚自身不得再为已损坏的中间状态递归备份。
    static thread_local bool rollback_in_progress = false;
    std::filesystem::path rollback_path;
    bool rollback_ready = false;

    EnsureBuiltinSections();
    CJsonOwner root = LoadJsonFile(path, error);
    if (!root || !json_is_object(root.get())) return false;
    CSnapshotReader root_reader(root.get());
    if (root_reader.String("format") != snapshot_magic)
    {
        error = "Not a FlorrBt hot reload snapshot";
        return false;
    }
    if (root_reader.UInt32("container_version") > container_version)
    {
        error = "Snapshot container is newer than this server";
        return false;
    }
    if (!ValidateRewardFences(root_reader, error)) return false;
    const std::string snapshot_app_version = root_reader.String("app_version");
    if (!snapshot_app_version.empty() && snapshot_app_version != florrbt::version)
    {
        LOG_WARN("hot_reload", "Restoring snapshot from FlorrBt v" + snapshot_app_version + " with " +
                                   std::string(florrbt::version_label));
    }
    json_t* sections = const_cast<json_t*>(root_reader.Node("sections"));
    if (!json_is_object(sections))
    {
        error = "Snapshot sections object is missing";
        return false;
    }
    if (root_reader.UInt32("container_version") >= 2 && !json_object_get(sections, "extensions"))
    { error = "Required extensions section is missing"; return false; }

    const char* key = nullptr;
    json_t* section = nullptr;
    json_object_foreach(sections, key, section)
    {
        const SSnapshotSectionCodec* codec = FindSectionCodec(key);
        CSnapshotReader section_reader(section);
        if (!codec && section_reader.Bool("required", true))
        {
            error = "This server does not understand required snapshot section " + std::string(key);
            return false;
        }
    }

    for (const SSnapshotSectionCodec& codec : SectionCodecs())
    {
        json_t* section_value = json_object_get(sections, codec.key.c_str());
        if (!section_value)
        {
            if (!codec.required) continue;
            error = "Required snapshot section is missing: " + codec.key;
            return false;
        }
        CSnapshotReader section_reader(section_value);
        const std::uint32_t saved_version = section_reader.UInt32("version");
        if (saved_version > codec.version)
        {
            error = "Snapshot section " + codec.key + " is newer than this server";
            return false;
        }
        if (saved_version < codec.version)
        {
            if (!codec.migrate)
            {
                error = "Snapshot section " + codec.key + " requires a migration from version " +
                        std::to_string(saved_version);
                return false;
            }
            json_t* section_data = json_object_get(section_value, "data");
            if (!codec.migrate(saved_version, section_data, error)) return false;
            json_object_set_new(section_value, "version", json_integer(codec.version));
        }
    }

    if (!ValidateSnapshotStructure(server, sections, error)) return false;

    if (!rollback_in_progress)
    {
        rollback_path = path;
        rollback_path += ".before_restore." + std::to_string(server.GetTick());
        std::string backup_error;
        if (!Capture(server, rollback_path, backup_error))
        {
            error = "Cannot create hot-reload rollback snapshot: " + backup_error;
            return false;
        }
        rollback_ready = true;
    }

    server.SetTickForRestore(root_reader.UInt64("tick"));
    server.Extensions().BeginRestore();

    constexpr std::array phases = {
        ESnapshotRestorePhase::CreateObjects,      ESnapshotRestorePhase::RestoreState,
        ESnapshotRestorePhase::ResolveReferences, ESnapshotRestorePhase::RebuildDerivedData,
        ESnapshotRestorePhase::Validate,
    };
    for (ESnapshotRestorePhase phase : phases)
    {
        for (const SSnapshotSectionCodec& codec : SectionCodecs())
        {
            const json_t* section_value = json_object_get(sections, codec.key.c_str());
            if (!section_value) continue;
            CSnapshotReader section_reader(section_value);
            if (!codec.restore(server, section_reader.Node("data"), section_reader.UInt32("version"), phase, error))
            {
                if (error.empty()) error = "Failed to restore snapshot section " + codec.key;

                const std::string restore_error = error;
                if (rollback_ready)
                {
                    std::string rollback_error;
                    rollback_in_progress = true;
                    const bool rolled_back = CHotReloadSnapshotService::Restore(server, rollback_path, rollback_error);
                    rollback_in_progress = false;
                    std::error_code cleanup_error;
                    std::filesystem::remove(rollback_path, cleanup_error);
                    if (!rolled_back)
                    {
                        error = restore_error + "; rollback failed: " + rollback_error;
                        LOG_ERROR("hot_reload", error);
                    }
                    else
                    {
                        error = restore_error;
                        LOG_WARN("hot_reload", "Snapshot restore failed and live state was rolled back: " + error);
                    }
                }
                return false;
            }
        }
    }

    server.Extensions().RefreshAllWorlds();
    if (rollback_ready)
    {
        std::error_code cleanup_error;
        std::filesystem::remove(rollback_path, cleanup_error);
    }
    return true;
}
