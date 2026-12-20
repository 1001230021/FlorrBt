#include "network_module.h"
#include "../server.h"
#include "../Game/gameworld.h"
#include "../Game/player.h"
#include "../Game/room_config.h"
#include "../Game/systems/player_lifecycle_service.h"
#include "../HotReload/snapshot_archive.h"
#include <cstdlib>

namespace
{
// 房间配置入口：等待世界由扩展声明；未挂载扩展的世界回退到控制器自身。
struct SRoomConfigRoute
{
    IRoomConfigProvider* provider = nullptr;
    // 扩展声明的入口受客户端特征权限约束；控制器回退路径保持旧行为。
    bool feature_gated = false;
};

SRoomConfigRoute RouteFor(CPlayer& player)
{
    auto* world = player.GetWorld();
    if (!world) return {};
    if (auto* provider = world->Extensions().Find<IRoomConfigProvider>()) return {provider, true};
    return {dynamic_cast<IRoomConfigProvider*>(world->GetController()), false};
}

// 房间配置限流：每次提交最多 64 条改动。
constexpr std::size_t room_config_max_changes = 64;
constexpr std::size_t room_config_max_path = 128;
constexpr std::size_t room_config_max_value = 512;
// 集合参数是整表 JSON，单独放宽；总消息仍受 16KB 控制面上限约束。
constexpr std::size_t room_config_max_collection = 8192;

std::string ReadString(const json_t* object, const char* key)
{
    const json_t* value = json_object_get(object, key);
    return value && json_is_string(value) ? std::string(json_string_value(value)) : std::string();
}
}

bool INetworkModule::QueueRoomConfigSchema(CPlayer& player, bool force)
{
    const auto* world = player.GetWorld();
    if (!world || !player.IsConnected() || !player.IsAuthenticated() || world->IsRecovering()) return false;
    const SRoomConfigRoute route = RouteFor(player);
    if (!route.provider) return false;
    if (route.feature_gated && !m_server.Extensions().CanUseFeature(player, "room_config", feature_access::view))
        return false;

    const std::string payload = route.provider->BuildSchemaJson(player);
    if (payload.empty() || payload.size() > max_service_payload_size) return false;
    const SWorldHandle world_ref{world->GetId(), world->GetInstanceGeneration()};
    auto& cached = m_room_config_cached[player.GetId()];
    // schema 自带 revision，控制器切换后字段表会变化，因此按内容去重而不是只比修订号。
    if (!force && cached.valid && cached.world == world_ref && cached.payload == payload) return true;

    ServerMessage message;
    message.type = static_cast<ServerMessage::Type>(0x23);
    message.service_payload = payload;
    if (!QueueMessage(player, message)) return false;
    cached.world = world_ref;
    cached.payload = payload;
    cached.valid = true;
    return true;
}

bool INetworkModule::QueueRoomConfigState(CPlayer& player)
{
    const auto* world = player.GetWorld();
    if (!world || !player.IsConnected() || !player.IsAuthenticated() || world->IsRecovering()) return false;
    const SRoomConfigRoute route = RouteFor(player);
    if (!route.provider) return false;
    if (route.feature_gated && !m_server.Extensions().CanUseFeature(player, "room_config", feature_access::view))
        return false;

    ServerMessage message;
    message.type = static_cast<ServerMessage::Type>(0x24);
    message.service_payload = route.provider->BuildStateJson(player);
    if (route.feature_gated && !m_server.Extensions().CanUseFeature(player, "room_config", feature_access::edit))
    {
        std::unique_ptr<json_t, decltype(&json_delete)> state(json_loads(message.service_payload.c_str(), 0, nullptr), json_delete);
        if (!state || !json_is_object(state.get())) return false;
        json_object_set_new(state.get(), "canEdit", json_false());
        json_object_set_new(state.get(), "canStart", json_false());
        char* encoded = json_dumps(state.get(), JSON_COMPACT);
        if (!encoded) return false;
        message.service_payload = encoded;
        std::free(encoded);
    }
    // canEdit 取决于接收者身份，因此状态消息不做去重。
    return !message.service_payload.empty() && message.service_payload.size() <= max_service_payload_size &&
           QueueMessage(player, message);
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
        if (player && player->IsAuthenticated() && player->GetWorld() == &world)
        {
            // 切换玩法会改变字段表，先补发 schema；值未变时由内容缓存去重。
            QueueRoomConfigSchema(*player);
            QueueRoomConfigState(*player);
        }
}

void INetworkModule::HandleRoomConfigRequest(CPlayer& player, const std::string& payload)
{
    const SRoomConfigRoute route = RouteFor(player);
    auto* world = player.GetWorld();
    auto reply = [&](const std::string& request_id, const SConfigApplyResult& result) {
        // 先同步状态再回执，客户端才能在同一帧里先重建基线、再显示字段错误。
        if (world && result.ok) BroadcastRoomConfigState(*world);
        else QueueRoomConfigState(player);
        QueueRoomConfigResult(player, request_id, result);
    };
    if (!route.provider || !world)
    {
        SConfigApplyResult failed;
        failed.errors.push_back({"room", SConfigErrorCode::Locked, "not in a waiting room"});
        QueueRoomConfigResult(player, "", failed);
        return;
    }
    json_error_t error{};
    std::unique_ptr<json_t, decltype(&json_delete)> root(json_loadb(payload.data(), payload.size(), 0, &error), json_delete);
    if (!root || !json_is_object(root.get()) || json_integer_value(json_object_get(root.get(), "v")) != 1)
    {
        SConfigApplyResult failed;
        failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "malformed room config request"});
        reply("", failed);
        return;
    }
    const std::string request_id = ReadString(root.get(), "requestId");
    if (ReadString(root.get(), "action") == "query")
    {
        // 只读玩家也能主动获取配置；打开面板不依赖欢迎包的发送时机。
        if (route.feature_gated && !m_server.Extensions().CanUseFeature(player, "room_config", feature_access::view))
            return;
        QueueRoomConfigSchema(player, true);
        QueueRoomConfigState(player);
        return;
    }
    if (route.feature_gated && !m_server.Extensions().CanUseFeature(player, "room_config", feature_access::edit))
    {
        SConfigApplyResult failed;
        failed.errors.push_back({"room", SConfigErrorCode::Permission, "room config is read-only"});
        reply(request_id, failed);
        return;
    }
    const json_t* changes = json_object_get(root.get(), "changes");
    if (!json_is_array(changes) || json_array_size(changes) == 0 || json_array_size(changes) > room_config_max_changes)
    {
        SConfigApplyResult failed;
        failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "invalid change count"});
        reply(request_id, failed);
        return;
    }

    std::vector<SConfigChange> parsed;
    parsed.reserve(json_array_size(changes));
    for (std::size_t index = 0; index < json_array_size(changes); ++index)
    {
        const json_t* entry = json_array_get(changes, index);
        if (!json_is_object(entry))
        {
            SConfigApplyResult failed;
            failed.errors.push_back({"", SConfigErrorCode::InvalidValue, "invalid change entry"});
            reply(request_id, failed);
            return;
        }
        SConfigChange change;
        change.path = ReadString(entry, "path");
        change.reset = json_is_true(json_object_get(entry, "reset"));
        change.value = ReadString(entry, "value");
        const std::size_t value_limit =
            change.path == "controller.entries" ? room_config_max_collection : room_config_max_value;
        if (change.path.empty() || change.path.size() > room_config_max_path ||
            (!change.reset && change.value.size() > value_limit))
        {
            SConfigApplyResult failed;
            failed.errors.push_back({change.path, SConfigErrorCode::InvalidValue, "invalid path or value size"});
            reply(request_id, failed);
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

    if (const json_t* expected = json_object_get(root.get(), "expectedRevision"))
    {
        const std::string state = route.provider->BuildStateJson(player);
        std::unique_ptr<json_t, decltype(&json_delete)> current(json_loads(state.c_str(), 0, nullptr), json_delete);
        const json_t* revision = current ? json_object_get(current.get(), "revision") : nullptr;
        if (!json_is_integer(expected) || !json_is_integer(revision) ||
            json_integer_value(expected) != json_integer_value(revision))
        {
            SConfigApplyResult failed;
            failed.errors.push_back({"room", SConfigErrorCode::StaleRevision, "配置已更新，请检查最新数值后重新应用"});
            reply(request_id, failed);
            return;
        }
    }
    const SConfigApplyResult result = route.provider->Apply(player, parsed);
    if (result.ok) m_room_config_cached[player.GetId()].valid = false;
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
