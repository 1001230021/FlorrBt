# 等待房配置扩展

等待房的房间设置（room cfg）由世界级扩展 `extension.room_config` 声明，客户端从快捷栏的齿轮按钮打开。
扩展只做**声明与门面**，配置的权威数据仍在 `CWaitingController`，避免出现第二份状态。

## 1. 分层

```text
CWaitingRoomConfigExtension (World scope, 仅等待世界)
  ├─ IClientFeatureExtension   → 声明 room_config 入口、权限、排序
  └─ IRoomConfigProvider       → schema / state / apply 门面
CWaitingController
  ├─ SWaitingControllerConfig  → 唯一的配置数据
  └─ IRoomConfigProvider       → 同一接口的兜底实现（未挂载扩展的世界）
network_room_config
  ├─ 优先 world.Extensions().Find<IRoomConfigProvider>()
  ├─ 没有扩展时回退 dynamic_cast<IRoomConfigProvider*>(controller)
  └─ 协议不变：0x23 schema / 0x24 state / 0x25 result / 0xfd 请求
```

网络层不再 `include` 等待控制器头，只依赖 `src/Server/Game/room_config.h`。

## 2. 挂载

- `SWorldExtensionConfig::room_config` 决定是否创建扩展实例。
- `IWorldModule::CreateWorld` 在控制器键为 `world_controller.waiting` 时置位；
  玩法世界（PvP、死斗、沙盒、开放世界……）不挂载。
- 热重载快照写入 `extension_config.room_config`；旧快照缺项时按控制器类型推断，
  保证恢复后扩展与控制器一致。

## 3. 客户端入口

```text
feature { key:"room_config", icon:"settings",
          surfaces:QuickActions, interaction:Panel, order:40,
          access:view | (canEdit ? edit : 0) }
```

- 快捷栏按钮是否可见**只看服务端特征清单**，与 schema 是否已到达无关。
- 只读玩家（非房主且玩法策略为 OwnerOnly）仍可打开面板核对设置，提交由服务端拒绝。
- `/world_feature <world> room_config readonly` 只保留 `view`，网络层在 apply 前拦截。
  文本 `/setting` 仍只受控制器权限（房主 / 玩法策略）约束，不受该只读规则限制。
- 离开等待世界后清单里不再有该键，`refreshClientFeatures` 会隐藏按钮并调用 `toggle(false)` 关闭面板。

客户端不再有“收到 schema 才显示按钮”的分支；schema/state 仍走原有消息，面板渲染逻辑不变。

## 4. 提交

`0xfd` 请求 → `IRoomConfigProvider::Apply` → `CWaitingController::ApplyConfigChanges`：

1. 复制候选配置，逐条解析 path/value；
2. 房间字段校验 + `CreateWorldController` 组合校验；
3. 全部通过才提交并 `config_revision++`，失败不改任何字段；
4. 成功后向世界内所有玩家补发 schema（控制器切换会改变字段表）与 state，再回执。

同一 `requestId` 重放返回上次结果；世界规则降级为只读时返回 `Permission`。

## 5. 测试

| 覆盖 | 位置 |
|---|---|
| 等待世界声明特征、provider 路由、只读降级、热重载保留 | `tests/runtime/test_accounts_and_rooms.cpp`（`WaitingRoomConfigIsDeclaredByTheWaitingWorldExtension`） |
| 原子提交、跨字段冲突、reset、房主权限、开局锁定、schema 内容 | `tests/test_room_config.cpp` |
| 包格式与解码 | `tools/test_room_config_protocol.mjs` |
| 面板控件、滑块单次提交、只读与错误定位 | `tools/test_room_config_ui.mjs` |
| 特征驱动入口、只读、撤销 | `tools/test_room_config_feature.mjs` |
