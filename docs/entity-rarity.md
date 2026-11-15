# 实体品质模型（Exotic）

## 结论

实体只持有一个**实际品质**；Exotic 是实体上的布尔标记，不再是实体的品质值。

```cpp
struct SEntityRarity
{
    ERarity actual = ERarity::Null; // 所有数值、内容表、掉落、图鉴使用
    bool exotic = false;            // 只影响技能资格与线上表现
};

ResolveEntityRarity(ERarity requested); // Exotic -> { Common, true }，其余原样
```

`CEntity` 是唯一存储点：

- `GetRarity()` / `Rarity()`：实际品质，永远不是 `ERarity::Exotic`。
- `IsExotic()`：Exotic 标记。
- `NetworkRarity()`：线上展示品质；Exotic 实体仍然发送 `ERarity::Exotic`。
- `InitializeRarity()`：创建时赋值，不触发重建。
- `SetRarity()` / `SetExoticRarity()`：生命周期中修改，触发 `OnRarityChanged` 重建。

## 创建边界

`ERarity::Exotic` 只允许出现在输入、旧存档和命令中。解析点：

| 入口 | 解析方式 |
|---|---|
| `CreateMob` | 先解析，实际品质用于 `BuildStats`/controller；Exotic 标记在创建后设置 |
| 花瓣工厂 | 先解析实际品质取 `GetPetalStats`，创建后设置标记 |
| `CDrop` / 投射物 / 血祭仪式 | 构造时 `InitializeRarity` |
| 旧热重载快照 | `rarity == Exotic` 时按 `{Common, true}` 迁移 |

默认实际品质为 `Common`；需要「Exotic 但实际为 Super」时，在调用边界传入 `actual`（当前 API 已支持 `ResolveEntityRarity(requested, actual)`，命令层尚未暴露参数）。

## 各系统规则

| 系统 | 使用 |
|---|---|
| 生物/花瓣属性 | 实际品质 |
| 内容 switch / 常量表 | 实际品质；实体不会再传 Exotic |
| 技能资格 | `IsExotic() || SupportsMobSkillAtLeast(实际品质, tier)`；统一入口 `CMobBase::CanUseSkillTier` |
| 技能数值参数 | 实际品质 |
| 掉落 | 实际品质 |
| 图鉴 | 实际品质；Exotic 击杀完全不计入 |
| 协议实体快照 | `NetworkRarity()`：Exotic 实体发送 Exotic |
| 热重载快照 | `rarity` 存实际品质，`exotic` 存标记 |

## 生命周期修改

- 生物：按新实际品质重建 `SMobStats`（保留当前血量比例）、半径、质量，并重建非玩家控制器的技能档位。
- 花瓣：按新实际品质重建基础/最终属性、半径、血量、质量。
- 掉落/投射物/仪式：只更新字段，数值在使用时读取。
- 槽位里的 `m_stored_rarity` 不会自动改写；运行中改品质后重新装备仍按槽位保存值生成。

## 图鉴

- 服务端 `QueueMobInfo` 拒绝 `ERarity::Exotic`。
- `RecordCodexKill` 忽略 Exotic。
- 掉落结算跳过 Exotic 生物的图鉴计数与 delta。
- 客户端 `codexRarityOrder` 过滤 Exotic，`codexKillCount` 不再合并到 Common。

## 测试

- `ExpansionNativeStatsAndExoticHornetEligibilityStaySeparate`（实际品质、Exotic 标记、技能数、生命周期改品质）
- `ExpansionHotReloadPreservesDerivedPetalsDebtsChargesAndDamageAttribution`（Exotic 快照 round-trip）
- `CodexIgnoresExoticKills`
- `MobInfoNetworkRequiresUnlockAndHandlesFragmentedRequests`（Exotic 不再解锁 Common）
- `tools/test_codex_ui.mjs`（客户端图鉴不合并）

## 已知边界

- 只有 Super 及以上才定义参数表的能力（Rock 攻击、Termite Overmind 禁疗等），Exotic 按实际 Common 品质取不到这些表；当前不会为 Exotic 伪造高档参数。若需要「Exotic 解锁技能但用最低档参数」，应显式为 Common 增加参数表，而不是恢复 `SkillProfileRarity`。
- 运行中改品质会重建控制器，可能丢失原控制器内部的短时状态；玩家控制中的生物保留控制器。
