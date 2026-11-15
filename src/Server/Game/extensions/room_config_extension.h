#pragma once
#include "../extension.h"
#include "../room_config.h"
#include <array>

class CWaitingController;

// 等待世界声明房间配置入口：快捷栏按钮、权限与 schema/state/apply 路由都从这里走。
// 配置数据仍归 CWaitingController 所有，扩展只做声明与门面，避免出现第二份权威状态。
class CWaitingRoomConfigExtension final : public CExtension,
                                          public IClientFeatureExtension,
                                          public IRoomConfigProvider
{
  public:
    const SExtensionDescriptor& Descriptor() const override;
    std::span<const std::string_view> FeatureKeys() const override;
    void DescribeFeatures(const CPlayer&, std::vector<SClientFeature>&) const override;
    std::string BuildSchemaJson(const CPlayer&) const override;
    std::string BuildStateJson(const CPlayer&) const override;
    SConfigApplyResult Apply(const CPlayer&, const std::vector<SConfigChange>&) override;
};
