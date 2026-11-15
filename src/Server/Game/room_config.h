#pragma once
#include <cstdint>
#include <string>
#include <vector>

class CPlayer;

enum class SConfigErrorCode : std::uint8_t
{
    InvalidValue,
    InvalidCombination,
    Locked,
    Permission,
    StaleRevision,
    UnknownKey,
};

struct SConfigChange
{
    std::string path;
    std::string value;
    bool reset = false;
};

struct SConfigError
{
    std::string path;
    SConfigErrorCode code = SConfigErrorCode::InvalidValue;
    std::string message;
};

struct SConfigApplyResult
{
    bool ok = false;
    std::vector<std::string> applied;
    std::vector<SConfigError> errors;
};

// 房间配置能力：世界扩展负责声明与路由，具体存储仍归世界控制器所有。
// 网络层只依赖本接口，不再直接 dynamic_cast 等待控制器。
class IRoomConfigProvider
{
  public:
    virtual ~IRoomConfigProvider() = default;
    // 三处入口都带玩家：世界作用域的扩展通过玩家解析当前世界的控制器。
    virtual std::string BuildSchemaJson(const CPlayer& player) const = 0;
    virtual std::string BuildStateJson(const CPlayer& player) const = 0;
    virtual SConfigApplyResult Apply(const CPlayer& player, const std::vector<SConfigChange>& changes) = 0;
};
