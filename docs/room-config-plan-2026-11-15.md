# 房间配置与命令层实现计划（2026-11-15）

状态：计划稿，未实施。目标是后续可以用低思考成本照着写代码。
前置设计：[命令注册表设计稿](command-registry-2026-11-15.md)

## 0. 范围与非目标

本期交付：

1. `room_config.apply` 原子写入 + schema/state 下发 + 等待房配置面板。
2. 核心命令注册表（只覆盖 chat/skill/talent，线上字节不变）。
3. 客户端指令层最小集：`say`、`bind`、`ui.open`、`room.set`。

非目标（后续阶段）：

- 移动/攻防的指令化（继续走 `input.frame`，不改节拍）。
- 经济命令迁移、协议哈希协商、集合的增删排序（消息格式预留，不实现服务端字段）。

## 1. 关键决策

| 决策 | 选择 | 理由 |
|---|---|---|
| 控制面编码 | **JSON 字符串 + 长度前缀** | 配置是低频、嵌套结构（集合/子字段），手写二进制偏移易错且烧 token；热路径仍全二进制 |
| 新包类型 | 客户端 `0xfd`；服务端 `0x23/0x24/0x25` | 0xfd 与 0x23–0x25 当前未占用 |
| 协议版本 | **1.1.5** | 新增消息，需要两端同步 |
| 修订号 | `uint32_t config_revision`，每次成功提交 +1，随快照保存 | 并发冲突检测 |
| 权限默认 | 新房间：创建者账号可编辑/开局；旧快照无 owner：保持“任何人可编辑” | 不破坏现有行为，新增安全边界 |
| 集合支持 | 消息格式支持 `collections`，本期服务端不产生集合字段 | 先满足 `vector` 扩展，不扩大本期改动 |
| 控制器 `map` 参数 | 从死斗/沙盒 `ParamSchema` 移除（保留读取兼容） | 与房间 `map` 重名且实际无效 |

## 2. 协议

### 2.1 通用封包

```text
u8  type
u16 json_len          // 小端，上限 16384（与现有 ClientFeatures/AccountLinks/MobInfo 一致）
u8  json[json_len]    // UTF-8，payload 总长必须等于 json_len + 3
```

所有控制面消息共用，直接复用现有 `ClientFeatures/AccountLinks/MobInfo` 的 JSON 服务态编码模式。JSON 内必须带 `"v": 1`；未知 `v` 直接拒绝。

### 2.2 客户端 → 服务端 `RoomConfigRequest`（0xfd）

```json
{
  "v": 1,
  "requestId": "18446744073709551615",   // u64 十进制字符串，避免 JS 精度问题
  "expectedRevision": 7,
  "changes": [
    {"path": "room.map", "value": "data/maps/test.tmj"},
    {"path": "controller.start_team", "value": "4"},
    {"path": "controller.spectator_team", "reset": true}
  ]
}
```

约束：`changes` 1..64 条；`path` ≤128 字节；`value` ≤512 字节；`requestId` 由客户端递增生成，重试必须复用原值。

### 2.3 服务端 → 客户端 `RoomConfigSchema`（0x23）

```json
{
  "v": 1,
  "hash": "9f2c...",                 // FNV-1a 32 位十六进制
  "controller": "world_controller.pvp",
  "groups": [{"id": "room", "label": "房间", "order": 0}],
  "fields": [
    {
      "path": "controller.start_team",
      "scope": "controller",
      "type": "int",
      "label": "首个参赛阵营",
      "description": "2–254",
      "default": "2",
      "min": 2, "max": 254, "step": 1,
      "control": "slider",           // 建议值，客户端可忽略
      "group": "match",
      "order": 10,
      "writable": true
    }
  ],
  "collections": [],
  "actions": [
    {"id": "start", "label": "开始游戏", "command": "start", "enabled": true}
  ]
}
```

字段类型：`int | float | bool | string | enum`。
`enum` 额外带 `options: [{"value":"2","label":"2"}]`。
集合（预留）：`{path,label,minItems,maxItems,canAdd,canRemove,canReorder,layout:{kind:"list"|"grid",columns},itemFields:[...]}`。
`actions.command` 只能引用已注册命令；客户端校验未知命令则禁用。

### 2.4 服务端 → 客户端 `RoomConfigState`（0x24）

```json
{
  "v": 1,
  "revision": 7,
  "started": false,
  "canEdit": true,
  "canStart": true,
  "values": {
    "room.map": {"value": "data/maps/test.tmj", "effective": "data/maps/test.tmj", "source": "explicit"},
    "controller.start_team": {"value": null, "effective": "2", "source": "config-default"}
  },
  "counts": {},
  "itemIds": {}
}
```

`source`：`explicit | config-default | room-default | unset`。
发送时机：进入等待房、成功提交后广播、0xf5 状态请求、热重载恢复后首次进入。

### 2.5 服务端 → 客户端 `RoomConfigResult`（0x25）

```json
{
  "v": 1,
  "requestId": "...",
  "revision": 8,
  "accepted": false,
  "errors": [{"path": "controller.spectator_team", "code": "invalid_combination", "message": "观战阵营与参赛阵营重叠"}]
}
```

错误码：`unknown_key | invalid_type | invalid_range | invalid_combination | locked | stale_revision | permission | no_waiting_room | throttled | too_large`。
提交成功后服务端先发 Result，再向房间广播 State。

## 3. 服务端实现

### 3.1 新增/修改文件

| 文件 | 改动 |
|---|---|
| `src/Shared/room_config_msg.h` | JSON 收发结构：`SRoomConfigRequest/Result`、`SRoomConfigSchema/State`、打包函数、长度校验 |
| `src/Shared/network_msg.h` | 加入 0xfd/0x23/0x24/0x25 常量与 `ServerMessage` 字段、`GetPackedSize/pack/parse` |
| `src/Server/Game/controller_params.h/.cpp` | `CControllerParams::Erase`、`Keys()`、`SControllerParamInfo` 追加 `min/max/step/control/enum` 元数据 |
| `src/Server/Game/controllers/waiting/waiting_controller.h/.cpp` | owner、revision、`BuildSchema/BuildState/ApplyConfigChanges/CanEdit/CanStart`、快照字段 |
| `src/Server/Module/network_module.h/.cpp` | 解析 0xfd、排队 0x23/0x24/0x25、Welcome 后附带、0xf5 附带、广播 |
| `src/Server/report.cpp` | `/create` 记录 owner；`/setting` 改为调用 `ApplyConfigChanges` |
| `match_rules.cpp` / `ant_kingdom_controller.cpp` / `sandbox_controller.cpp` / `deathmatch_controller.cpp` | 补 min/max/control；移除死斗/沙盒 `map` 参数 |
| `src/Shared/version.h`、`web/src/version.js`、`CMakeLists.txt` | 1.1.5 |

### 3.2 等待房配置模型

`SWaitingControllerConfig` 追加：

```cpp
std::string owner_account;              // 空 = 旧房间，保持开放
std::uint64_t owner_session_generation = 0;  // 仅审计
std::uint32_t config_revision = 0;
```

新增公开方法：

```cpp
std::string BuildSchemaJson() const;
std::string BuildStateJson(const CPlayer& player) const;
bool CanEditConfig(const CPlayer& player) const;
bool CanStartRoom(const CPlayer& player) const;
SConfigApplyResult ApplyConfigChanges(const CPlayer& player,
                                      const std::vector<SConfigChange>& changes);
```

`ApplyConfigChanges` 算法（必须整单成功或整单不变）：

1. 校验：等待房、未开局、`CanEditConfig`、修订号匹配。
2. `candidate = m_config`（深拷贝，含 `CControllerParams`）。
3. 逐条应用：`reset` → `Erase`；否则规范化 key、按 schema 校验类型/范围后 `Set`。
4. 房间字段校验：地图可解析、控制器可用且非 waiting、policy 合法、min_players 1..255。
5. 跨字段校验：`CreateWorldController(controller, candidate.params)`，异常转 `invalid_combination`。
6. 控制器切换时删除新 schema 中不存在的 `controller.*`。
7. 提交：`m_config = candidate`，`config_revision++`（溢出回 1），返回 ok。
8. 失败：不写任何字段，返回错误列表。

### 3.3 权限

- `/create` 成功后：`dynamic_cast<CWaitingController*>(world->GetController())->SetOwner(reporter.GetAccountName(), reporter.SessionGeneration())`。
- `CanEditConfig`：`owner_account.empty() || player.GetAccountName() == owner_account`。
- `CanStartRoom`：同上；`/start` 与 action `start` 都走它。
- 管理员覆盖本期不做，留 TODO。

### 3.4 网络层

- 解析循环新增 `0xfd` 分支：解析 JSON → 限流（每玩家 10 次/5 秒）→ 取 `player.GetWorld()` 的等待控制器 → `ApplyConfigChanges` → 回 `Result`；成功则广播 `State`。
- `QueueWelcome` 内追加：如果目标世界控制器是等待房，则 `Schema + State` 一起入队（同一缓冲区，失败一并重试）。
- `0xf5`（状态请求）处理里追加 `State`。
- 新增私有方法：`bool QueueRoomConfigSchema(CPlayer&)`、`bool QueueRoomConfigState(CPlayer&)`、`void BroadcastRoomConfigState(CGameWorld&)`。

### 3.5 `/setting` 兼容

- 解析成 `SConfigChange` 后调用同一入口；成功回复保持现有文案，失败回复 `errors[0].message`。
- 支持旧 key 别名：`map/controller/policy/min_players` → `room.*`；控制器参数裸 key → `controller.*`。

## 4. 客户端实现

### 4.1 文件

| 文件 | 内容 |
|---|---|
| `web/src/room_config_client.js` | 收发 0xfd/0x23/0x24/0x25，pending 请求、超时、重连重发 |
| `web/src/room_config_ui.js` | 通用渲染器 + 控件注册表 + 草稿/应用/错误展示 |
| `web/src/client_instructions.js` | `say/bind/ui.open/room.set` 解析与执行、bind 持久化 |
| `web/src/protocol.js` | `packRoomConfigRequest`、解析三个服务端消息 |
| `web/src/game.js` | 消息分发、等待房入口按钮、键盘绑定拦截、`ui.open room_config` |
| `web/src/command_ids.js` | 核心命令 ID 镜像（与 C++ 对齐） |

### 4.2 控件注册表

```text
int    + min/max + control=slider → range + 数字输入
int    + min/max                  → 数字输入
float  + min/max + step           → 数字输入（或 slider）
bool                              → 开关
enum                              → 下拉/分段
string (path 在白名单)             → 下拉（地图）
string 其他                       → 文本框
未知 type/control                 → 只读文本 + “请用指令修改”
```

滑块只在 `change`/`pointerup` 提交；拖动期间仅改本地草稿。`Apply` 一次发送所有脏字段（单个 request）。

### 4.3 面板行为

- 仅在收到 `Schema` 且世界为等待房时显示入口（HUD 按钮“房间设置”）。
- 分组渲染；字段顺序按 `group.order` + `field.order`。
- 顶部显示 `已修改` 未保存计数；`Apply` 期间禁用；`Reset` 恢复 `effective` 值。
- 错误按 `path` 标红；`stale_revision` 时提示“配置已被其他人修改”，用随后广播的 State 重建草稿。
- `started=true` 或 `canEdit=false` 时整表只读。
- 集合渲染（用测试 schema 验证，本期无服务端字段）：网格/列表、点击成员进入子页面编辑、`counts/itemIds` 驱动。

### 4.4 客户端指令

```text
say <text>              → chat.say（当前频道）
say /setting ...        → chat.say（服务端按命令处理）
bind <key> <instruction>
ui.open <panel>         → 本地
room.set <path>=<value> → room_config.apply（当前 revision，单条）
room.apply              → 打开面板
```

- 解析：空白分词，支持双引号；未知指令提示错误且不发送。
- `bind` 存 `localStorage["fbt.bindings.v1"]`；按键在非输入框、非死亡时拦截。
- 绑定可覆盖移动键，但需在原有输入处理之前消费。

## 5. 命令注册表（第一阶段）

新增 `src/Shared/command_ids.h` 与 `web/src/command_ids.js`：

```text
1 input.frame      sustained   binary  0xF8
2 chat.say         instant     binary  0xF1
3 skill.use        instant     binary  0xF9
4 talent.allocate  instant     binary  0xF4
5 economy.craft    transaction binary  0xFA
6 economy.forge    transaction binary  0xFA
7 loadout.set      transaction binary  0xFA
8 room_config.apply transaction control 0xFD
```

- 客户端加 `sendCommand(id, args)`：内部仍调用现有 pack 函数，**字节不变**。
- 第一阶段只把 chat/skill/talent 的发送点改为 `sendCommand`，其他不动。
- C++ 侧只加常量与一张静态表（供测试/未来路由用），不改变现有处理函数。
- 测试：JS/C++ 命令表 ID、名称、形状一致（node 读取头文件或共享 JSON）。

## 6. 分阶段任务

### P1 命令注册表（不动线上字节）

1. 新增两个 `command_ids` 文件。
2. `web/src/game.js` 的 `packChat/packSkill/packTalentRequest` 调用点改走 `sendCommand`。
3. 新增 `tools/test_command_registry.mjs`：两端一致性、ID 唯一。
4. 回归：现有 chat/skill/talent 测试与 180 字节限制。

验收：抓包字节与改前一致；测试全绿。

### P2 服务端配置核心

1. 扩展 `SControllerParamInfo` 元数据（min/max/step/control/enum），补四个控制器 schema。
2. 移除死斗/沙盒 `map` 参数。
3. `CControllerParams::Erase/Keys`。
4. 等待房 owner/revision + `ApplyConfigChanges` + schema/state JSON 构建。
5. `/setting` 改走同一入口。
6. 新增 `tests/test_room_config.cpp`（10 个用例，见下）。
7. CMake 加入测试文件；版本 1.1.5。

验收：`/setting` 行为不回归；原子性/权限/修订号用例通过。

### P3 协议与网络

1. `network_msg.h` 新包常量、`ServerMessage` 字段、pack/parse。
2. 客户端 `0xfd` 解析、限流、Result/State 发送与广播。
3. Welcome 与 0xf5 附带 Schema/State。
4. `tools/test_room_config_protocol.mjs`：round-trip、超大包、坏 JSON、未知版本。

验收：进入等待房收到 Schema+State；提交成功广播；旧客户端不受影响。

### P4 客户端面板

1. `room_config_client.js` + `room_config_ui.js`。
2. `game.js` 消息分发与入口按钮。
3. `tools/test_room_config_ui.mjs`：控件映射、滑块只发一次、错误定位、stale、集合合成用例、窄屏。
4. 手动浏览器验收：桌面/手机、只读、应用失败、开局后锁定。

### P5 客户端指令

1. `client_instructions.js` + `bind` 持久化。
2. `game.js` 键盘拦截与 `ui.open` 映射。
3. `tools/test_client_instructions.mjs`：引号、未知指令、bind 覆盖、输入框不拦截。

## 7. 测试矩阵

| 层 | 用例 |
|---|---|
| C++ | schema 唯一/可解析；原子失败；stale；locked；permission；reset source；切换控制器丢未知参数；地图默认控制器；JSON round-trip；快照恢复 owner/revision |
| 协议 | 三消息 round-trip；长度上限；坏 JSON；未知 v；requestId 字符串精度 |
| UI | 每种控件；未知 control 降级；滑块单次提交；脏字段一次提交；字段错误；stale 重建；集合合成渲染与下钻 |
| 指令 | say/bind/ui.open/room.set；引号；未知指令；输入框/死亡时不拦截 |
| 回归 | 现有 chat/skill/talent/economy、Welcome、快照、热重载 |

## 8. 兼容与回滚

- 旧客户端：`parseServerMessage` 对未知类型返回 `{type:0xff}`，不会断线；新消息会被安全忽略，无需按版本过滤（已核实 [protocol.js](/D:/VSProject/FlorrBt/web/src/protocol.js:797)）。
- 旧服务端：新客户端收不到 Schema，不显示入口；`room.set` 不可用。
- 回滚：移除四类消息与入口即可；owner/revision 字段为空/0 时行为等同旧版。
- 快照：旧存档 owner 为空、revision 0；新字段只增不改。

## 9. 仍需确认

1. 新房间 owner 是否同时限制 `/start`（计划：是；旧房间保持开放）。
2. 控制面使用 JSON 是否接受（计划：是；若不接受则改为等价的紧凑二进制，工作量约 +1 天）。
3. `room.set` 的文本形式是否第一版就要（计划：要，成本低且方便宏）。

## 实现进度（2026-11-15）

已完成 P1–P5，协议升至 **1.1.5**。

- P1：`src/Shared/command_ids.h` 与 `web/src/command_ids.js` 镜像；chat/skill/talent 发送改走 `encodeCommand`，字节逐位不变（`tools/test_command_registry.mjs`）。
- P2：等待房 `config_revision`、房主记录、`ApplyConfigChanges` 整单提交、schema/state 投影、`/setting` 共用入口；7 项 C++ 专项。
- P2 补充：配置/开局权限改由 `IGameController::RoomAccessPolicy()` 声明，默认仅房主；沙盒未开启权限管理时保持所有人可配置。对应测试 `RoomAccessPolicyComesFromTheTargetController`。
- P3：0xFD 请求与 0x23/0x24/0x25 三个 JSON 控制面消息；Welcome/状态请求附带；提交后先广播 State 再回 Result，保证字段错误不会被状态刷新覆盖。
- P4：`room_config_ui.js` 通用面板（枚举/滑条/开关/数字/文本、分组、恢复默认、只读、错误定位）；`tools/test_room_config_ui.mjs` 用 headless Edge 验证滑块只提交一次与合并提交。
- P5：`client_instructions.js` 支持 `say/bind/unbind/ui.open/room.set/room.apply`，聊天白名单前缀（`/bind`、`/ui`、`/room set`、`/room apply`）在客户端消费，其余仍发往服务端。

验证：C++ `RoomConfig` 7/7、`RoomAccess` 1/1、`Room` 12/12；Node 命令表、协议、指令层、面板浏览器回归全部通过。全量运行时回归与发布构建另行记录。
- 全量回归：运行时 **260/260**、标准测试 **130/130**；Node 命令表、协议、指令层、面板浏览器回归、Bubble 输入均通过。
- 已知既有失败（与本批无关）：`test_menu_death_integration` 的死亡肖像 x 断言、`test_scene_layers` 的焦点框样式断言。
