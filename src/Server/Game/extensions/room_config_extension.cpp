#include "room_config_extension.h"
#include "../controllers/waiting/waiting_controller.h"
#include "../gameworld.h"
#include "../player.h"

namespace
{
// 只有等待世界、玩家已认证且不在恢复期时才暴露配置入口。
CWaitingController* ControllerFor(const CPlayer& player)
{
    auto* world = player.GetWorld();
    if (!world || !player.IsAuthenticated() || world->IsRecovering()) return nullptr;
    return dynamic_cast<CWaitingController*>(world->GetController());
}
}

const SExtensionDescriptor& CWaitingRoomConfigExtension::Descriptor() const
{
    static const SExtensionDescriptor value{"extension.room_config", EExtensionScope::World, 1, {}, false};
    return value;
}

std::span<const std::string_view> CWaitingRoomConfigExtension::FeatureKeys() const
{
    static constexpr std::array<std::string_view, 1> keys{"room_config"};
    return keys;
}

void CWaitingRoomConfigExtension::DescribeFeatures(const CPlayer& player, std::vector<SClientFeature>& out) const
{
    CWaitingController* controller = ControllerFor(player);
    if (!controller) return;
    SClientFeature feature;
    feature.key = "room_config";
    feature.title = "ui.quick.roomConfig";
    // 快捷栏入口复用设置的齿轮图标，客户端按 key 自行决定具体样式。
    feature.icon = "settings";
    feature.surfaces = static_cast<std::uint8_t>(EFeatureSurface::QuickActions);
    feature.interaction = EFeatureInteraction::Panel;
    feature.order = 40;
    feature.access = feature_access::view;
    // 只读玩家仍可打开面板核对房间设置，编辑与开局权限由控制器判定。
    if (controller->CanEditConfig(player)) feature.access |= feature_access::edit;
    out.push_back(std::move(feature));
}

std::string CWaitingRoomConfigExtension::BuildSchemaJson(const CPlayer& player) const
{
    CWaitingController* controller = ControllerFor(player);
    return controller ? controller->BuildConfigSchemaJson() : std::string();
}

std::string CWaitingRoomConfigExtension::BuildStateJson(const CPlayer& player) const
{
    CWaitingController* controller = ControllerFor(player);
    return controller ? controller->BuildConfigStateJson(&player) : std::string();
}

SConfigApplyResult CWaitingRoomConfigExtension::Apply(const CPlayer& player, const std::vector<SConfigChange>& changes)
{
    SConfigApplyResult result;
    CWaitingController* controller = ControllerFor(player);
    if (!controller)
    {
        result.errors.push_back({"room", SConfigErrorCode::Locked, "not in a waiting room"});
        return result;
    }
    return controller->ApplyConfigChanges(player, changes);
}
