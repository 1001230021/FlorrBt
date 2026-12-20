#include "network_module.h"
#include "../Game/systems/mob_info.h"
#include "../HotReload/snapshot_archive.h"
#include <cstdlib>

bool INetworkModule::QueueMobInfo(CPlayer& player, const ClientMobInfoRequest& request)
{
    if (!player.IsAuthenticated()) return false;
    const auto now = std::chrono::steady_clock::now();
    auto& budget = m_mob_info_budgets[player.GetId()];
    if (budget.session != player.SessionRef()) budget = {player.SessionRef(), 8.0, now};
    budget.tokens = std::min(8.0, budget.tokens + std::chrono::duration<double>(now - budget.updated).count() * 12.0);
    budget.updated = now;
    const bool throttled = budget.tokens < 1.0;
    if (!throttled) budget.tokens -= 1.0;

    auto payload = MakeJsonObject(); CSnapshotWriter writer(payload.get());
    writer.Field("schema", 1); writer.Field("requestId", request.request_id);
    writer.Field("mobType", request.mob_type); writer.Field("rarity", request.rarity);
    writer.UInt64("revision", game_config::GetConfigRevision());
    const auto has_kill = [&](ERarity rarity) {
        const auto key = (std::uint32_t(request.mob_type) << 8) | std::uint32_t(rarity);
        const auto found = player.GetCodex().find(key);
        return found != player.GetCodex().end() && found->second > 0;
    };
    const auto rarity = static_cast<ERarity>(request.rarity);
    // Expensive 不进入图鉴：没有独立列，也不能用它的击杀解锁任何列。
    const bool unlocked = rarity != ERarity::Expensive && has_kill(rarity);
    const auto info = !throttled && unlocked ? BuildMobInfo(static_cast<EMobType>(request.mob_type), rarity) : std::nullopt;
    writer.Field("available", info.has_value());
    writer.Field("reason", throttled ? "busy" : unlocked ? "unknown" : "locked");
    if (info)
    {
        const auto& stats = info->stats;
        auto fields = MakeJsonObject(); CSnapshotWriter values(fields.get());
        values.Field("health", stats.max_health); values.Field("healthMax", stats.max_health * info->maximum_health_scale);
        values.Field("damage", stats.damage); values.Field("armor", stats.armor);
        values.Field("radius", stats.radius * info->minimum_radius_scale); values.Field("radiusMax", stats.radius * info->maximum_radius_scale);
        values.Field("mass", stats.mass); values.Field("horizon", stats.horizon);
        values.Field("speed", stats.max_velocity); values.Field("acceleration", stats.acceleration);
        values.Field("turnSpeed", stats.turn_speed); values.Field("pickupRange", stats.max_absorb_range);
        values.Field("detectionMultiplier", stats.detection_multiplier); values.Field("extraHits", stats.extra_hit_num);
        values.Field("segments", info->segment_count);
        writer.Node("stats", fields.release());
    }
    char* raw = json_dumps(payload.get(), JSON_COMPACT);
    if (!raw) return false;
    ServerMessage message; message.type = ServerMessage::Type::MobInfo;
    message.service_payload = raw; std::free(raw);
    return QueueMessage(player, message);
}
