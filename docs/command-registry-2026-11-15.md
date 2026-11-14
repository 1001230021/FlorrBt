# 客户端指令层与通讯命令注册表（设计稿）

状态：设计已确认，未实施。
目标：在不改变现有手感与线上字节的前提下，给客户端加一层原子命令 IR，为配置写入器、bind/宏、测试与外部工具复用。

## 1. 两层模型

```text
客户端指令（本地，可 bind / 可组合 / 可录制）
  bind q say hi
  move_toward 100 200
  ui.open inventory
        │ 展开
        ▼
通讯命令（上线，类型化、可鉴权、可回执）
  chat.say
  input.frame（持续）
  skill.use
  room_config.apply
```

- `bind` 永远不上线，只存在于客户端。
- 一条客户端指令可展开为 0/1/多条通讯命令。
- 服务端下发的“按钮动作”只描述通讯命令与参数，不描述本地指令。

## 2. 命令形状

| 形状 | 语义 | 例子 |
|---|---|---|
| instant | 一次请求，一次结果 | `chat.say`、`skill.use`、`talent.allocate` |
| sustained | 开始/更新/停止，服务端按 tick 采样 | `input.frame`（移动、攻防、挖掘） |
| transactional | requestId + expectedRevision，幂等可重放 | `economy.*`、`room_config.apply` |

## 3. 注册表条目

```text
CommandSpec {
  id            // 稳定字符串 + 数值 ID
  direction     // 目前仅 C→S
  shape         // instant | sustained | transactional
  wire          // 复用现有包类型与字节布局
  args          // 类型化参数表
  result        // 结果事件/回执
  idempotency   // none | sequence | requestId
  rate          // 限流类别
  sinceVersion / deprecated
}
```

握手交换核心命令集哈希：核心命令严格匹配，扩展命名空间按能力协商降级。

## 4. 核心命令表（v1，复用现有字节）

| id | 线上格式 | 形状 | 参数 | 结果 |
|---|---|---|---|---|
| `input.frame` | 0xF8，16 字节 | sustained | `sequence:u32`、`target_tick:u64`（当前恒 0）、`move_x/move_y:int8`、`attack/defend/dig` 位 | 无直接回执；服务端延迟 1..8 tick 调度 |
| `chat.say` | `ClientChatRequest` | instant | 频道 flag、UTF-8 文本 ≤180 字节 | 聊天事件/回显 |
| `skill.use` | `ClientSkillRequest` | instant | 技能序号 | 技能反馈；同刻只允许一个在途 |
| `talent.allocate` | `ClientTalentRequest` | instant | 节点 id/rarity/rank 列表 | OwnerState（state_observed，不是事务回执） |
| `economy.craft` / `economy.forge` / `loadout.set` | `ClientEconomyRequest` | transactional | requestId、expectedRevision、inventory/actor scope、载荷 | `EconomyResult` + 回执 |
| `room_config.apply` | 新增包（待定） | transactional | requestId、expectedRevision、patch[] | 字段错误 + 新状态 |
| `snapshot.ack` | `ClientSnapshotAck` | 传输层 | base id | 不进 IR |

`ClientOperate`（Equip/Unequip/Chores）是旧路径，保留解码做兼容，不扩展、不加入新 UI。

## 5. 手感不变量（重构不得改变）

1. 移动输入是连续模拟量：指针/摇杆向量 → 量化到 1/127 → 变化时发送，或每 1/20s 心跳发送；`target_tick` 恒为 0，服务端按 1..8 tick 夹取延迟。
2. 轴映射保持现状：客户端发送前做一次 X/Y 交换，服务端控制器再换回；这是既有兼容行为，不在重构中“修正”。
3. 序列号只在成功入队后递增；发送失败保持原序号与 `lastInput`，下次重发。
4. 输入帧不批量、不重传、不合并；过期帧由服务端按序丢弃。
5. 死亡、断线、返回菜单、场景切换时立即清空持续输入并补发停止帧（沿用现有 `releaseInputHolds`/`flushInput` 路径）。
6. 攻击与防御来源独立（键盘、toggle、触屏可叠加）；输入框获得焦点时释放键盘来源。
7. 聊天 ≤180 字节；以 `/` 开头走命令分发，不发聊天频道。
8. 经济事务 requestId/revision/scope 由客户端保留原包重试，不重新生成；重复请求返回原回执。
9. 技能请求同时只允许一个在途，超时不自动重试。
10. 天赋回执是“状态已观察”，不得当成事务成功。

## 6. 客户端指令表（v1）

| 指令 | 展开 |
|---|---|
| `say <text>` / `say /setting ...` | `chat.say` |
| `move <x> <y>` / `move_stop` | 持续 `input.frame` |
| `attack on/off`、`defend on/off`、`dig on/off` | 持续 `input.frame` 标志位 |
| `use <slot>` | `skill.use` |
| `talent <...>` | `talent.allocate` |
| `room.set <path>=<value>`、`room.apply` | `room_config.apply` |
| `ui.open <panel>` | 本地，不上线 |
| `bind <key> <instruction>` | 本地绑定表 |
| `macro.run <name>` | 本地序列展开 |

## 7. 服务端下发动作描述

- 只允许引用已注册的核心命令；不得携带可执行内容或字符串模板。
- 例：`{ labelKey, command: "room_config.apply", fixedArgs: { patch: [...] } }`。
- 客户端校验命令 ID 是否在本地注册表；未知则禁用并提示。
- 服务端始终重新鉴权与校验参数，不因“自己下发的动作”而跳过。

## 8. 改造范围

1. 新增共享注册表（先手写，稳定后再考虑代码生成），含 ID、形状、参数、限流、版本。
2. 客户端新增 IR 与分发器：所有 UI 动作先构造 IR，再复用 `protocol.js` 现有编码器；不改变字节。
3. 服务端新增命令路由：把 IR ID 映射到现有处理函数（`HandleChatRequest`、`HandleSkillRequest`、`HandleEconomyRequest`、`HandleTalentRequest`）。
4. 配置：抽取等待房 `ApplyRoomConfigChanges`，新增 `room_config.apply` 包；`/setting` 作为文本编码保留。
5. 旧 `ClientOperate` 路径标记为 deprecated，逐步移除调用方。
6. 测试：输入节拍黄金用例、聊天命令分流、经济幂等、配置原子提交、未知命令降级。

## 9. 风险

- 注册表双份漂移：用单一来源 + 哈希校验。
- 误改输入节拍：先加黄金测试再迁移。
- 把服务端动作描述做成 UI DSL：只允许命令引用与固定参数。
- 把快照/事件塞进命令层：服务端→客户端仍是事件与快照。
