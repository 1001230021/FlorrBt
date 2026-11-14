#include "network_module.h"
#include "../server.h"
#include "../Game/gamecontrollers/waitingcontroller.h"
#include "../Game/gameworld.h"
#include "../Game/player.h"
#include "../Game/systems/player_lifecycle_service.h"
#include "../HotReload/snapshot_archive.h"
#include <cstdlib>

namespace
{
CWaitingController* WaitingControllerFor(const CGameWorld* world)
{
    return world ? dynamic_cast<CWaitingController*>(world->GetController()) : nullptr;
}

// 房间配置限流：每次提交最多 64 条改动。
constexpr std::size_t room_config_max_changes = 64;
constexpr std::size_t room_config_max_path = 128;
constexpr std::size_t room_config_max_value = 512;

std::string ReadString(const json_t* object, const char* key)
{
    const json_t* value = json_object_get(object, key);
    return value && json_is_string(value) ? std::string(json_string_value(value)) : std::string();
}
}

bool INetworkModule::QueueRoomConfigSchema(CPlayer& player, bool force)
{
    const auto* world = player.GetWorld();
    auto* waiting = WaitingControllerFor(world);
    if (!waiting || !player.IsConnected() || !player.IsAuthenticated() || world->IsRecovering()) return false;
    const SWorldHandle world_ref{world->GetId(), world->GetInstanceGeneration()};
    const auto revision = waiting->GetConfig().config_revision;
    auto& cached = m_room_config_cached[player.GetId()];
    if (!force && cached.world == world_ref && cached.revision == revision) return true;

    ServerMessage message;
    message.type = static_cast<ServerMessage::Type>(0x23);
    message.service_payload = waiting->BuildConfigSchemaJson();
    if (message.service_payload.size() > max_service_payload_size || !QueueMessage(player, message)) return false;
    cached.world = world_ref;
    cached.revision = revision;
    return true;
}

bool INetworkModule::QueueRoomConfigState(CPlayer& player)
{
    CPlayer* target = &player;
    const auto* world = target->GetWorld();
    auto* waiting = WaitingControllerFor(world);
    if (!waiting || !target->IsConnected() || !target->IsAuthenticated() || world->IsRecovering()) return false;

    ServerMessage message;
    message.type = static_cast<ServerMessage::Type>(0x24);
    message.service_payload = waiting->BuildConfigStateJson(target);
    // canEdit 取决于接收者身份，因此状态消息不做去重。
    return message.service_payload.size() <= max_service_payload_size && QueueMessage(*target, message);
}

bool INetworkModule::QueueRoomConfigResult(CPlayer& player, const std::string& request_id,
                                           const SConfigApplyResult& result)
{
    auto data = MakeJsonObject();
    CSnapshotWriter writer(data.get());
    writer.Field("v", 1);
    writer.Field("requestId", request_id);
    writer.Field("accepted", result.ok);
    auto errors = MakeJsonArray();
    for (const SConfigError& error : result.errors)
    {
        auto entry = MakeJsonObject();
        CSnapshotWriter item(entry.get());
        item.Field("path", error.path);
        item.Field("code", static_cast<int>(error.code));
        item.Field("message", error.message);
        AppendJson(errors.get(), entry.release());
    }
    writer.Node("errors", errors.release());
    char* raw = json_dumps(data.get(), JSON_COMPACT);
    if (!raw) return false;
    ServerMessage message;
    message.type = static_cast<ServerMessage::Type>(0x25);
    message.service_payload = raw;
    std::free(raw);
    return message.service_payload.size() <= max_service_payload_size && QueueMessage(player, message);
}

void INetworkModule::BroadcastRoomConfigState(CGameWorld& world)
{
    for (CPlayer* player : world.Players())
        if (player && player->IsAuthenticated() && player->GetWorld() == &world) QueueRoomConfigState(*player);
}

void INetworkModule::HandleRoomConfigRequest(CPlayer& player, const std::string& payload)
{
    auto* waiting = WaitingControllerFor(player.GetWorld());
    auto reply = [&](const std::string& request_id, const SConfigApplyResult& result) {
        // 先同步状态再回执，客户端才能在同一帧里先重建基线、再显示字段错误。
        if (result.ok) BroadcastRoomConfigState(*player.GetWorld());
        else QueueRoomConfigState(player);
        QueueRoomConfigResult(player, request_id, result);
    };
    if (!waiting)
    {
        { SConfigApplyResult failed; failed.errors.push_back({"room", SConfigErrorCode::Locked, "not in a waiting room"}); reply("", failed); }
        return;
    }

    json_error_t error{};
    std::unique_ptr<json_t, decltype(&json_delete)> root(json_loadb(payload.data(), payload.size(), 0, &error), json_delete);
    if (!root || !json_is_object(root.get()) || json_integer_value(json_object_get(root.get(), "v")) != 1)
    {
        { SConfigApplyResult failed; failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "malformed room config request"}); reply("", failed); }
        return;
    }
    const std::string request_id = ReadString(root.get(), "requestId");
    const json_t* changes = json_object_get(root.get(), "changes");
    if (!json_is_array(changes) || json_array_size(changes) == 0 || json_array_size(changes) > room_config_max_changes)
    {
        { SConfigApplyResult failed; failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "invalid change count"}); reply(request_id, failed); }
        return;
    }

    std::vector<SConfigChange> parsed;
    parsed.reserve(json_array_size(changes));
    for (std::size_t index = 0; index < json_array_size(changes); ++index)
    {
        const json_t* entry = json_array_get(changes, index);
        if (!json_is_object(entry))
        {
            { SConfigApplyResult failed; failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "invalid change entry"}); reply(request_id, failed); }
            return;
        }
        SConfigChange change;
        change.path = ReadString(entry, "path");
        change.reset = json_is_true(json_object_get(entry, "reset"));
        change.value = ReadString(entry, "value");
        if (change.path.empty() || change.path.size() > room_config_max_path ||
            (!change.reset && change.value.size() > room_config_max_value))
        {
            { SConfigApplyResult failed; failed.errors.push_back({change.path, SConfigErrorCode::InvalidValue, "invalid path or value size"}); reply(request_id, failed); }
            return;
        }
        parsed.push_back(std::move(change));
    }

    // 幂等：同一 requestId 重放直接返回上次结果。
    auto& last = m_room_config_last_request[player.GetId()];
    if (!request_id.empty() && last.id == request_id)
    {
        SConfigApplyResult replay;
        replay.ok = last.ok;
        replay.applied = last.paths;
        if (!last.error.empty()) replay.errors.push_back({"", SConfigErrorCode::InvalidValue, last.error});
        QueueRoomConfigResult(player, request_id, replay);
        return;
    }

    const SConfigApplyResult result = waiting->ApplyConfigChanges(player, parsed);
    if (waiting->GetConfig().config_revision != m_room_config_cached[player.GetId()].revision)
        m_room_config_cached[player.GetId()].revision = 0; // 让 schema 在下次请求时重发
    if (!request_id.empty())
    {
        last = {};
        last.id = request_id;
        last.ok = result.ok;
        last.paths = result.applied;
        last.error = result.errors.empty() ? std::string() : result.errors.front().message;
    }
    reply(request_id, result);
}
