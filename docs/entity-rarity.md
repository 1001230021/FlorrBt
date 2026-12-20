# 实体品质模型（Expensive）

## 结论

实体只持有一个**实际品质**；Expensive 是实体上的布尔标记，不再是实体的品质值。

Expensive（扩展／擴展）是原 Exotic 的名称替换，数值标识仍为 `12`，不改变属性、技能资格、掉落、图鉴或协议版本。

```cpp
struct SEntityRarity
{
    ERarity actual = ERarity::Null; // 所有数值、内容表、掉落、图鉴使用
    bool expensive = false;            // 只影响技能资格与线上表现
};

ResolveEntityRarity(ERarity requested); // Expensive -> { Common, true }，其余原样
```

`CEntity` 是唯一存储点：

- `GetRarity()` / `Rarity()`：实际品质，永远不是 `ERarity::Expensive`。
- `IsExpensive()`：Expensive 标记。
- `NetworkRarity()`：线上展示品质；Expensive 实体仍然发送 `ERarity::Expensive`。
- `InitializeRarity()`：创建时赋值，不触发重建。
- `SetRarity()` / `SetExpensiveRarity()`：生命周期中修改，触发 `OnRarityChanged` 重建。

## 创建边界

`ERarity::Expensive` 只允许出现在输入、旧存档和命令中。解析点：

| 入口 | 解析方式 |
|---|---|
| `CreateMob` | 先解析，实际品质用于 `BuildStats`/controller；Expensive 标记在创建后设置 |
| 花瓣工厂 | 先解析实际品质取 `GetPetalStats`，创建后设置标记 |
| `CDrop` / 投射物 / 血祭仪式 | 构造时 `InitializeRarity` |
| 旧热重载快照 | `rarity == Expensive` 时按 `{Common, true}` 迁移 |

默认实际品质为 `Common`；需要「Expensive 但实际为 Super」时，在调用边界传入 `actual`（当前 API 已支持 `ResolveEntityRarity(requested, actual)`，命令层尚未暴露参数）。

## 兼容旧输入与快照

- 命令和地图品质文本以 `Expensive` / `expensive` 为规范名称，接受缩写 `exp`；旧名称 `exotic` 与缩写 `ex` 仅作为读取别名。
- 新热重载快照只写 `expensive` 布尔字段，`rarity` 继续保存实际品质；恢复时保留两者，例如 `{rarity: Super, expensive: true}`。
- 读取快照时，优先读取 `expensive`，缺失时读取旧字段 `exotic`；两者都缺失时，数值品质 `12` 按 `{Common, true}` 迁移。
- 标记字段必须是 JSON 布尔值；同时存在新旧字段时必须一致，否则拒绝恢复。旧字段名与旧文本别名仅用于兼容，不再输出。

## 各系统规则

| 系统 | 使用 |
|---|---|
| 生物/花瓣属性 | 实际品质 |
| 内容 switch / 常量表 | 实际品质；实体不会再传 Expensive |
| 技能资格 | `IsExpensive() || SupportsMobSkillAtLeast(实际品质, tier)`；统一入口 `CMobBase::CanUseSkillTier` |
| 技能数值参数 | 实际品质 |
| 掉落 | 实际品质 |
| 图鉴 | 实际品质；Expensive 击杀完全不计入 |
| 协议实体快照 | `NetworkRarity()`：Expensive 实体发送 Expensive |
| 热重载快照 | `rarity` 存实际品质，`expensive` 存标记 |

## 生命周期修改

- 生物：按新实际品质重建 `SMobStats`（保留当前血量比例）、半径、质量，并重建非玩家控制器的技能档位。
- 花瓣：按新实际品质重建基础/最终属性、半径、血量、质量。
- 掉落/投射物/仪式：只更新字段，数值在使用时读取。
- 槽位里的 `m_stored_rarity` 不会自动改写；运行中改品质后重新装备仍按槽位保存值生成。

## 图鉴

- 服务端 `QueueMobInfo` 拒绝 `ERarity::Expensive`。
- `RecordCodexKill` 忽略 Expensive。
- 掉落结算跳过 Expensive 生物的图鉴计数与 delta。
- 客户端 `codexRarityOrder` 过滤 Expensive，`codexKillCount` 不再合并到 Common。

## 测试

- `ExpensiveKeepsRarityTwelveInEntitySnapshots`（固定编号与报文字节）
- `ExpensiveHotReloadWritesCanonicalFlagsAndReadsLegacyEntityRecords`（生物、花瓣、导弹的新旧字段兼容与实际品质保留）
- `ExpansionNativeStatsAndExpensiveHornetEligibilityStaySeparate`（实际品质、Expensive 标记、技能数、生命周期改品质）
- `ExpansionHotReloadPreservesDerivedPetalsDebtsChargesAndDamageAttribution`（Expensive 快照 round-trip）
- `CodexIgnoresExpensiveKills`
- `MobInfoNetworkRequiresUnlockAndHandlesFragmentedRequests`（Expensive 不再解锁 Common）
- `tools/test_codex_ui.mjs`（客户端图鉴不合并）
- `tools/test_expensive_client.mjs`（三语言名称、说明、快捷名、认证反馈与幻影花瓣文本）

本次改名验证：标准 C++ 测试 136/136，Expensive 运行时专项 4/4、生物乱斗 9/9、图鉴权限 1/1；CMake 与启用 MySQL 的原生 Debug 服务端均构建成功。客户端语言键与占位符、相关 Node 回归、桌面/手机页面，以及三语言的品质说明和锁定状态均验证通过。

## 已知边界

- 只有 Super 及以上才定义参数表的能力（Rock 攻击、Termite Overmind 禁疗等），Expensive 按实际 Common 品质取不到这些表；当前不会为 Expensive 伪造高档参数。若需要「Expensive 解锁技能但用最低档参数」，应显式为 Common 增加参数表，而不是恢复 `SkillProfileRarity`。
- 运行中改品质会重建控制器，可能丢失原控制器内部的短时状态；玩家控制中的生物保留控制器。
