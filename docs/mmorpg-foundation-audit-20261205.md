# FBT 类 MMORPG 基础架构审查

审查日期：2026-12-05。依据当前工作区源码，包含尚未提交的修改。目标暂按“长期角色、持续存在的公共区域、小队副本、可扩展的 NPC 与成长玩法”理解。本次只审查并编写文档，没有修改游戏代码，也没有做容量压测。

后续已有部分基础项落地，见 [本轮实现记录](mmorpg-foundation-implementation-20261205.md)。以下保留审查当时的发现；当前能力以实现记录与源码为准。

## 结论与优先级

目前有一套可以继续演进的实时多人战斗底座，但长期角色、持续世界和通用玩法服务还未形成完整闭环。建议先做单进程权威的持久世界，保留花瓣实时战斗，再根据测量结果扩大规模。

| 优先级 | 当前缺口或限制 | 应先解决的实际问题 |
| --- | --- | --- |
| P0 | 普通奖励的成功反馈早于持久化确认 | 玩家看到领取成功后，进程崩溃可能丢失该次奖励 |
| P0 | 账号、角色、在线会话、受控身体未完全分离 | 下线重登、身体死亡或切换玩法时，角色归属和恢复规则不够独立 |
| P0 | 缺少常规角色位置与持久世界仓库 | 热重载恢复不等于日常重启、崩溃后的存档恢复 |
| P1 | NPC 交互、领域事件、任务奖励缺少共用契约 | 每加一种玩法都容易重复写校验、归属和奖励逻辑 |
| P1 | 战斗贡献与主动技能接口偏向现有花瓣/生物 | 辅助贡献、任务击杀、地面技能和打断难以共享统一结果 |
| P1 | 自然刷怪的休眠、清退策略承担了过多语义 | 长期 Boss、任务实体与普通可替换野怪需要不同生命周期 |
| P1 | 世界级事件广播尚未统一到观察者订阅规则 | 大地图中的特效流量、位面可见性与实体快照规则可能不一致 |
| P1 | 浏览器桥接缺少完整的游戏消息背压 | C++ 队列有界，不能保证 Node 桥接进程的待发数据也有界 |
| P2 | 存储采用全账号内存权威与快照发布 | 注册账号积累后需要按角色加载、提交；多进程部署还需要所有权控制 |
| 按玩法需要 | 独立装备实例、持久社交、内容 ID 扩容 | 词条装备、交易、离线队伍等应基于稳定身份，避免临时补丁 |

P0 指开放长期进度前应解决的基础项；P1 可与第一批 MMO 玩法一起建设；P2 在规模或部署方式需要时推进。

## 已有且应保留的基础

- **实体与世界引用已有完整身份。** `SEntityHandle` 包含世界、实体及代数；`SWorldHandle`、`SPlayerSessionRef` 可防止旧异步结果误作用到复用 ID 的新对象。见 [entity.h](../src/Server/Game/entity.h) 第 22 行、[extension.h](../src/Server/Game/extension.h) 第 24 行附近。
- **跨世界迁移已有事务边界。** `CWorldTransfer`、准备阶段、预检、提交通知和回滚不必重做。未来持久位置更新需要接入提交点。见 [world_transition.h](../src/Server/Game/world_transition.h)。
- **经济系统已有 revision、幂等回执和提交确认。** `ExecuteEconomyRequest`、`EconomyReceiptCommitted`、`CurrentSaveFence`、`IsSaveCommitted` 可以复用；Unique 归属与物品已经在同一持久化事务内提交。见 [account_store.h](../src/Server/Persistence/account_store.h) 第 64、280 行附近、[economy.h](../src/Shared/economy.h)。
- **权限与扩展已有组合机制。** `CExtensionRuntime`、依赖与版本声明、服务接口注入，以及客户端的会话/世界/实体身份校验，适合继续承载共用能力。见 [gamecontext.h](../src/Server/Game/gamecontext.h)、[extension.h](../src/Server/Game/extension.h)、[client_features.js](../web/src/client_features.js)。
- **状态效果已有来源与发布阶段。** `EffectSourceId`、分阶段减伤、事件结束后发布派生状态值得保留。通用战斗结果应在这些入口外形成明确契约。见 [state.h](../src/Server/Game/state.h)、[花瓣运行时契约](../src/Server/Game/entities/petals/INTEGRATION.md)。
- **刷怪部分已经数据化。** `CSpawnRuleSet::Load/Resolve` 支持配置、天气和时段；后续内容配置可以参照这一方式，不需要把现有系统全部推倒。见 [spawn_rules.h](../src/Server/Game/gamecontrollers/spawn_rules.h)。

## 1. 奖励应成为可确认、可重试的业务操作

**当前路径：** [drop.cpp](../src/Server/Game/entities/drop.cpp) 第 140 行附近的 `CDrop::PickUpTo()`，对普通物品调用 `ObtainPetalCard()` 后播报并销毁掉落；[player.cpp](../src/Server/Game/player.cpp) 第 691 行的该方法调用 `AddItem()` 后即可返回成功；[account_store.cpp](../src/Server/Persistence/account_store.cpp) 第 2000 行的 `AddItem()` 修改内存并请求异步保存。

[player_lifecycle_service.cpp](../src/Server/Game/systems/player_lifecycle_service.cpp) 第 327 行领取后的背包同步调用直接发送的 `QueueInventory()`；[network_module.cpp](../src/Server/Module/network_module.cpp) 第 1864 行其实已有等待保存屏障的 `QueueInventoryUpdate()`，普通领取尚未走这条确认路径。可以先统一提交后确认，再补业务奖励幂等，按步骤缩小风险。

后台保存有重试机制，但普通领取没有等待对应提交完成。因此“已在内存获得”“已向客户端反馈”“崩溃后可恢复”不是同一时点。`CSaveBatch` 可以合并保存，不能把普通领取自动变成已确认的持久业务操作。Unique 领取走另一条专用路径，应分别核对，不能把这个结论泛化成 Unique 账本不一致。

建议增加共用奖励服务：

```text
GrantReward(grant_id, recipient, reward_bundle, expected_scope)
GetGrantResult(grant_id)
OnGrantCommitted(grant_id, result)
```

- `grant_id` 由服务端生成，并能在重试、恢复时识别同一次奖励。客户端递增请求号与服务端奖励 ID 不宜混用一个序列。
- 物品、经验以及“已领取/任务已交付”等关联状态在明确的事务中提交；失败后返回可重试结果。
- Tick 内发起操作，异步提交完成后回到主线程确认。不要在战斗 Tick 同步等待数据库。
- 领取中的掉落应先预留，防止并发领取；完成后清理，失败后解除预留。若掉落也可恢复，必须保存领取关联，避免重启后重复发放。
- 现有经济回执只有有限历史窗口，长期的一次性任务奖励应有持久的业务领取标记或唯一约束，不能只依赖短期回执缓存。

未来任务交付、Boss 奖励、商店购买、邮件领取均应复用这套确认方式。不同业务可以有不同原子边界，不要求每一次碰撞都持久化。

## 2. 分开账号、角色、会话与受控身体

**当前情况：** [account_store.h](../src/Server/Persistence/account_store.h) 第 64 行的 `SPlayerAccount` 同时持有认证数据、等级、库存、装备、天赋与图鉴。已有稳定 `account_id`，但角色数据仍主要以账号名关联，检视中未发现独立的 `CharacterId` 模型。

[player.h](../src/Server/Game/player.h) 中的 `CPlayer` 同时持有 socket、会话、菜单、检查点及角色操作。它已经区分登录账号、临时进度作用域和受控 NPC 的装备作用域，这些保护应保留；`NpcInventory` 是附身身体的装备作用域，并不是商店或对话系统。

建议明确以下归属：

| 对象 | 保存什么 | 不应随什么销毁 |
| --- | --- | --- |
| Account | 认证、账号级权限、账号级解锁 | socket 断开 |
| Character | 等级、装备、位置、任务、永久成长 | 身体死亡或在线会话结束 |
| Session | 连接、输入、消息序号、恢复票据 | 不需要永久存在 |
| ControlledBody | HP、移动、碰撞、当前战斗态 | 按死亡/附身规则处理 |
| GameplayScope | 正式角色或某个隔离玩法中的进度/背包归属 | 必须显式切换，不能靠改登录名模拟 |

先做一账号一角色即可，无需同时开发多角色界面。可以逐步让 `CPlayer` 委托角色服务，不必一次性拆完所有成员。

拟议基础方法：`LoadCharacter(CharacterId)`、`BindCharacter(SessionRef, CharacterId)`、`ResolveControlledBody(CharacterId)`、`CommitCharacter(change_set, expected_version)`。异步回调同时校验角色身份、当前会话和相关作用域；角色事务的完成不能依赖旧 socket 仍然在线。

## 3. 区分热重载快照与正式角色/世界存档

**当前情况：** [hot_reload_snapshot.cpp](../src/Server/HotReload/hot_reload_snapshot.cpp) 第 3000 行的捕获和恢复覆盖了大量运行态，并有版本与回滚机制；检视中未发现独立的周期性持久世界仓库。账号常规记录没有一份类型明确的角色位置、实例归属和检查点记录。

现有行为也说明位置偏向会话续玩：

- [player.cpp](../src/Server/Game/player.cpp) 第 928 行的重新认证会清理检查点栈。
- 普通菜单续玩保留世界句柄、检查点，由重生流程入场，不是精确坐标恢复。
- [player_menu.cpp](../src/Server/Game/systems/player_menu.cpp) 第 106 行的 Garden 选择只重置下次入场位置与检查点，不清长期背包、等级、装备、天赋和图鉴。这是明确的现有规则，不应误称成删号。
- 断线宽限期保留当前 `CPlayer`，宽限结束后删除会话和身体。这不能代替无限期的角色离线状态。

还要区分协议入口：直接 `Login` 在保护期内可以复用身体；当前 `AccountLogin` 重连先返回开始菜单，再按菜单流程入场。统一角色服务时应保留或显式调整这两种产品行为，不能只测试一种重连路径。见 [network_module.cpp](../src/Server/Module/network_module.cpp) 第 2751、2781 行附近。

建议把需保留的数据分为三类：

1. **角色记录：** `CharacterLocation`（稳定区域/实例键、坐标、位面、安全点）、任务标记、持久状态、需要跨下线保留的冷却。
2. **世界记录：** 具名 Boss/宝箱/采集点的状态与刷新时间、永久地形变化、公共事件阶段。给它们稳定 `SpawnId/ObjectId`，不要把临时 EntityId 当长期标识。
3. **可重建运行态：** 普通野怪、短命投射物、纯视觉效果。重启后按规则生成即可，没必要逐帧保存全世界。

需要区分内容的 `AreaId`、持久的 `InstanceId` 和本进程的 `SWorldHandle`。重启后应重新解析持久身份，不能把带旧代数的运行时句柄直接当存档位置。

拟议方法：`SaveCharacterLocation()`、`LoadAreaState()`、`CommitWorldChanges()`、`ResolveLoginDestination()`、`RecoverInstance()`。明确副本已过期、地图缺失、存档坐标堵墙时的安全落点。跨区迁移的持久位置更新接现有迁移提交点，并规定崩溃中断时以哪份记录恢复。

账号 Flush 后再捕获世界，不自动构成两者的统一事务。一次性奖励、箱子领取、任务完成等跨边界操作需要专门的提交关联；普通位置可以采用较低频率保存和安全点回退。

## 4. 通用 NPC 交互与任务领域事件

### 交互入口

现有拾取、传送门、命令与模式专属操作可以满足当前玩法，但检视中未发现供商店、对话、采集、任务交付共同使用的交互服务。

建议引入：

```text
QueryInteractions(actor, target_handle)
TryInteract(actor, target_handle, action_id, option_revision, request_id)
```

服务端共同验证目标句柄/代数、世界、位面、距离、必要视线、任务资格、资源与冷却。客户端可提前显示提示和动作动画，权威领取、购买、传送仍由服务端执行。交互选项带版本，避免商店或任务状态变化后旧按钮继续生效。

### 事件入口

[combat_events.h](../src/Server/Game/systems/combat_events.h) 第 14 行的 `CCombatEventSystem` 负责命中相关状态变更的收集和统一发布；[game_services.h](../src/Server/Game/game_services.h) 的 `IGameEventSink` 主要负责出现、击败与掉落报告。二者都不是已经完备的任务领域事件流。

建议在规则成功提交后产生有类型的事实，例如 `EnemyDefeated`、`ItemGranted`、`AreaEntered`、`InteractionCompleted`。最少携带事件身份、角色/来源、区域/实例、对象定义、数量与原因。任务、成就和图鉴订阅这些事实，避免各自扫描世界或重复实现击杀归属。

临时战斗事实可仅在内存分发；会引发永久奖励或任务推进的事实，需要可重试的消费与持久业务标记。不要把通用发布订阅当成自动获得事务一致性。

## 5. 战斗结果、贡献和技能需要稳定契约

### 战斗结果

[entity.cpp](../src/Server/Game/entity.cpp) 第 129 行的 `TakeDamage()` 已包含权限检查和状态发布边界，但返回 `void`；第 169 行的 `NotifyDefeatOnce()` 主要把击败通知交给最后来源花朵。[entity.h](../src/Server/Game/entity.h) 第 221 行仍公开可修改的 `Health()` 引用。

建议在保留现有花瓣减伤阶段的基础上，逐步提供 `ApplyDamage(DamageRequest) -> DamageResult`、`ApplyHealing(HealRequest) -> HealResult`、`ResolveDefeat(DefeatContext)`。结果区分护盾损失、真实 HP 损失、过量、击败与归属；来源同时保存当前实体和持久角色身份，覆盖召唤、持续伤害和来源已离线的情况。

限制业务代码随意改 HP；初始化、恢复存档、管理员修改保留明确的专用入口，不应误触击杀和任务奖励。

### 贡献结算

[mob.h](../src/Server/Game/entities/mob.h) 第 36 行附近的 `CDamageData` 已记录伤害、账号与作用域；[open_reward_service.cpp](../src/Server/Game/gamecontrollers/open_reward_service.cpp) 第 234、307 行附近已处理队伍、伤害门槛和掉落人数上限。这不是“没有归属系统”，而是当前策略主要围绕 Open 模式的伤害贡献与在线玩家展开。

未来增加治疗、承伤、控制、助攻、跨区或离线贡献时，建议抽出可选的 `IContributionPolicy` 与 `ILootPolicy`，按一次遭遇记录稳定参与者身份，再生成奖励方案。先保留现有 Open 策略作为一种实现，不要默认把所有 MMO 玩法都套成最后一击或纯伤害排名。

### 主动能力

[mob.h](../src/Server/Game/entities/mob.h) 第 589 行的 `ISkillCasterMob` 当前以技能下标和目标指针施放；[player_controller.cpp](../src/Server/Game/controllers/player_controller.cpp) 第 291 行附近的手动施放使用朝向并传空目标。

若后续加入地面技能、读条、消耗、打断和队伍辅助，建议引入 `AbilityId`、`CastRequest`、`CastResult`、`CanStartCast()`、`TryStartCast()`、`InterruptCast()`，统一校验范围、目标方式、资源和冷却。原有生物专属技能可适配进去；花瓣碰撞战斗继续保留，不必改为传统锁定目标战斗。

## 6. 物品与经济：堆叠保留，业务事务扩展

[inventory.h](../src/Shared/inventory.h) 第 6 行的 `SInventoryItem` 只有花瓣类型、品质、数量，适合目前可互换的花瓣与材料。

如果将来需要随机词条、绑定、耐久、独立装备交易，再增加 `ItemDefinitionId` 与 `ItemInstanceId`，区分堆叠物和独立物品。实例属性由仓库保存，装备槽引用实例身份；不要把每份普通材料都强行做成独立对象。

[economy.h](../src/Shared/economy.h) 第 7 行当前只定义 Craft、Forge、Loadout。通用业务应在现有 revision/回执/提交屏障上扩展，逐步封装 `ConsumeItems()`、`GrantItems()`、`TransferItems()`、`CommitEconomyOperation()`，明确参与的全部角色与库存作用域。

当前 `ExecuteEconomyRequest` 已能声明其他参与账号，Unique 交换也涉及多账号，不应误判为完全不支持多方变更。但未来直接交易仍需双方确认、物品预留/托管、版本与撤销规则；邮件需要独立持久身份和领取标记，不能靠连续两次 `TakeItem/AddItem` 实现。

## 7. 持久世界需要明确休眠、清退和时间策略

[gameworld.cpp](../src/Server/Game/gameworld.cpp) 第 3051 行附近已有活跃视野和依赖收集；第 3115 行的 `RetireInactiveMobs()` 会清退一部分远离玩家的普通 Mob，Pallid 实体和挂载副本入口有例外。这对可重建的自然野怪合理，但长期内容不宜继续靠增加类型特判管理。

建议给生成记录/世界对象定义明确策略：

| 策略 | 适合对象 | 无玩家或重启时 |
| --- | --- | --- |
| 临时 | 投射物、短命特效 | 直接清理 |
| 可重建 | 普通自然野怪 | 可清退，之后按刷怪规则生成 |
| 具名持久 | Boss、宝箱、采集点、公共事件节点 | 保存状态和刷新时点，可卸载身体 |
| 副本归属 | 小队关卡、入口与其参与者 | 按副本寿命、恢复与关闭策略处理 |

每个时间参数还需说明属于哪种时间：战斗/移动使用模拟时间；网络超时和性能测量使用单调时间；跨下线冷却、刷新等按玩法选择持久截止时间。休眠或离线后按策略补算，不应逐帧补跑整段离线物理。

这尤其关系到剥离锁定、持续伤害、Buff、Boss 刷新与冷却：需要决定离线时暂停、继续、归零还是回安全点，再由共用时钟与恢复服务执行，不能让“有没有进视野”意外决定规则。

具体代码里已有不同处理：[gameworld.cpp](../src/Server/Game/gameworld.cpp) 第 2209 行的剥离推进每帧扫描 live Mob；普通状态、毒与破甲则沿活跃实体 Tick 推进，见 [mob.cpp](../src/Server/Game/entities/mob.cpp) 第 526、576 行附近。尚未形成通用唤醒补时入口。拟议 `AdvancePassiveState(elapsed)` 或截止期限调度，让适合补算的状态在唤醒时处理，避免每增加一种长期状态就全世界扫描一次。

房间也需要独立寿命策略：[world_module.cpp](../src/Server/Module/world_module.cpp) 第 597 行的空房回收默认 10 秒，并不适合直接承载需要离线保留的小队副本。公共常驻区、临时竞技房、可恢复副本应分别声明寿命和卸载条件。

## 8. 运行时预算、兴趣范围与端到端背压

### Tick 预算

[world_module.cpp](../src/Server/Module/world_module.cpp) 第 233 行逐个推进全部世界；[server.cpp](../src/Server/server.cpp) 的全局 Tick 串起输入、扩展、世界和输出。快照工作可以按不同 World 并行，但不能因此假定一张拥挤大图内也自动并行，见 [network_module.cpp](../src/Server/Module/network_module.cpp) 第 695 行附近。

单线程本身不妨碍先做 MMO。应先记录每区模拟、AI、碰撞、快照耗时，提供空图低频/休眠和热点准入策略。不要随意跳过活跃战斗 Tick；状态发布和迁移仍需保留已有阶段边界。以后按实测瓶颈决定按区并行或拆进程。

[server.cpp](../src/Server/server.cpp) 第 851 行附近最多连续追赶 4 Tick，之后跳过落后的调度期限，不补推进这段模拟时间。因此 `dt` 倒计时在持续过载下会随模拟变慢；日重置、离线刷新与长期到期时间不能直接复用战斗计时器。

### 兴趣范围与同步语义

实体快照**已经有 AOI、观察权限、优先级、实体数量和字节预算，以及增量 ACK**，见 [snapshot_service.cpp](../src/Server/Game/systems/snapshot_service.cpp) 第 470 行附近。应复用这套基础。

缺口在非快照事件：[network_module.cpp](../src/Server/Module/network_module.cpp) 第 1721 行的闪电链只检查同一 World，未按范围、位面或观察权限筛选；地形变化也全 World 发送。

建议增加 `PublishWorldEvent(event, InterestScope)`，作用域声明世界、位面、范围和必要的指定接收者，并统一调用观察权限。不同消息要分开处理：

- 临时视觉：可按观察范围裁剪、超时或丢弃。
- 可重建状态：带版本，可合并，客户端发现缺口后重拉。
- 持久地图变化：分块版本与重新订阅时的当前状态；不能仅把远处增量丢掉而没有补同步。
- 经济/任务等关键结果：提交后可查询或重试，不依赖一条临时特效消息作为成功凭据。

### 浏览器桥接队列

C++ 层已经会丢旧快照并限制发送缓存，见 [network_module.cpp](../src/Server/Module/network_module.cpp) 第 1268、1320 行。`QueueMessage()` 在满队列等情况下可返回 false，部分调用如闪电、图鉴增量未处理失败；需要按消息语义规定重试、重拉或允许丢失。

此外，[web_bridge_lib.js](../tools/web_bridge_lib.js) 第 280 行附近只对 Snapshot 合并/按积压丢弃；普通游戏消息直接写 WebSocket。[web_client_server.js](../tools/web_client_server.js) 第 107 行附近也直接 `tcp.write()`，未根据返回值暂停输入。桥接的 4 MB 双向保护当前限于 Debug 协议分支。

因此 C++ 缓存有界不等于整条链路有界。需要为游戏桥补总字节上限、高低水位、`drain` 恢复、慢连接处理与重同步。先补这条链路，不必因该问题更换 TCP/WebSocket。

扩容验证最少区分分散探索与同屏热点，记录各区 Tick 的 P95/P99、活跃/休眠实体数、快照大小/构建耗时、C++ 与 Node 待发字节、保存提交延迟和失败重试。已有性能统计可继续扩展；未压测前不承诺具体同时在线人数。

## 9. 存储规模与部署边界

[account_store.cpp](../src/Server/Persistence/account_store.cpp) 第 671 行的加载、1122 行附近的保存快照，以及 2473 行的查询，采用全账号内存集合和按名称查找。不可变快照缓存与后台保存降低了复制和 IO 成本，但仍会遍历持久账号集合。

这可以支持当前的单进程权威模型，具体容量需测量；随着注册账号数增长，建议增加按 ID 索引、按角色加载、脏记录提交与缓存回收。长期业务依赖角色仓库接口，逐步减少玩法文件直接调用全局静态账户存储。

多个游戏进程共用数据库前，还需 `AcquireOwner()`、`Commit(expected_version)`、`ReleaseOwner()` 等所有权租约与冲突拒绝；MySQL 事务本身不能阻止两个持有旧内存状态的游戏进程依次覆盖对方。区域分进程、跨进程迁移和服务拆分应在需要时再做。

## 10. Controller、客户端与内容扩展边界

当前 [服务端目录规范](../src/Server/Game/controllers/README.md) 和 [客户端目录规范](../web/src/controllers/README.md) 可以继续沿用。

- 区域/副本 controller 负责本区域规则、阶段与生成；实体 AI controller 负责移动和施放决策。两类 controller 不混用。
- 任务、角色、经济、社交等跨区域能力由共用服务承载；用已有扩展机制装配。不要把永久角色数据塞进某个 World controller 的私有字段。
- controller 通过服务提交业务意图，不自行发 SQL，不直接根据客户端声明发奖。
- 客户端按角色/库存/任务/交互等领域维护状态模块，再由 UI 和世界渲染读取；利用已有连接重置与权限机制，明确切世界、换受控身体、登出时哪些状态保留。
- [game.js](../web/src/game.js) 第 1623 行的收包、第 2602 行的快照应用和第 9057 行附近的绘制仍集中在大型编排文件。后续新领域不要继续增加大量分支；已有 controller 模块化和 `registerClientFeature` 是可复用起点。

另有两项按产品需要提前规划：

1. [party_extension.h](../src/Server/Game/extensions/party_extension.h) 说明当前队伍是会话关系，以玩家 ID/代数为核心；热重载快照不等于持久离线社交。若需要下线保队、好友或公会，改以稳定角色身份保存成员关系，在线位置单独映射。
2. [mod_mob_type.h](../src/Shared/mod_mob_type.h) 第 11 行的生物注册容量为 128，[inventory.h](../src/Shared/inventory.h) 的花瓣类型为 `uint8_t`。大量新内容前应规划稳定定义 ID 与协议迁移；长期存档 ID 不重排、不复用。复杂行为仍可用代码，数值、掉落、任务条件和对话适合版本化配置。

## 建议的实施顺序与验收

| 阶段 | 最小产出 | 验收场景 |
| --- | --- | --- |
| 1. 长期角色闭环 | 一账号一角色、角色存档/位置、安全落点、显式重置接口 | 断线超时后重登、正常重启与异常退出后，角色按定义恢复；Garden 只做约定的重置 |
| 2. 可靠奖励闭环 | 共用奖励服务、业务领取 ID、提交确认、可重试回执 | 领取中断线、保存失败、提交前后强杀进程、重复领取，结果符合持久化约定且不重复发放 |
| 3. 最小 MMO 玩法 | 一种 NPC 交互、一条任务、统一战斗事实、奖励复用 | 接任务→击杀/采集→交付→重登，进度与奖励一致，旧选项与重复包无效 |
| 4. 持续区域与副本 | 持久生成记录、时间策略、实例恢复/过期、安全返回、统一兴趣与桥接背压 | 无人区域重新激活、Boss 刷新、离线冷却、队伍副本重连与过期均有确定结果；慢连接不会无限积压 |
| 5. 扩容 | 有代表性的热点/分散场景压测、必要的查询/AOI/存储优化 | 用 Tick 与队列等实测指标判断瓶颈，再决定区域分片或多进程 |

前两阶段完成后，再大规模加任务、商店、交易、装备词条会更稳。它们也不要求先更换整个实体继承结构或网络协议栈。

## 审查范围

本报告依据源码路径与静态调用链；没有运行容量测试，也没有验证真实数据库故障恢复。关于“可能丢失奖励”“多进程覆盖”“规模增长成本”的判断均列出了对应机制和触发条件，不代表当前已在线复现。源码在持续修改，行号用于定位本次审查位置。
