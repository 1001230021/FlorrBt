# mob_pvp（生物乱斗）

等待房玩法 `world_controller.mob_pvp`：开局按配置表在地图上生成一批生物，统一以 **Expensive（扩展）** 出场
（技能资格全开），数值与技能参数取配置里的**实际品质**。不读取地图区域，位置只由配置与随机取点决定。

## 1. 配置

| 参数 | 类型 | 说明 |
|---|---|---|
| `max_mobs` | int 0–64，默认 `game_config.mob_pvp_max_mobs`（16） | 开局生成的生物总数；显式条目优先占位，剩余名额随机补足 |
| `controller.entries` | 集合（最多 32 项） | 简单结构体数组，见下 |

单条结构体：

```json
{"player":"alice","team":2,"mob":"Beetle","rarity":"Super","x":400,"y":300}
```

| 字段 | 说明 |
|---|---|
| `player` | 账号名；空 = 默认 AI 控制器 |
| `team` | 0 = 混战（DM），1–15 = 队伍；沿用实体 `Team()` 与 `CheckTeam` |
| `mob` | 生物类型名，必须在生成白名单内 |
| `rarity` | 实际品质（Common…Primordial）；Expensive 由生成时统一附加，不能填 |
| `x` / `y` | 地图像素坐标；服务端开局时 clamp 到地图内，落在墙里会就近找可站立点 |

跨字段规则：`entries.len() <= max_mobs`。整单校验失败不写任何字段；切换玩法会清掉生成表。

## 2. 生成分级（黑名单）

`src/Shared/mob_type.h` 与 `EMobType` 同层维护 `EMobSpawnClass`：

| 分级 | 含义 | 例子 |
|---|---|---|
| `Spawnable` | 可进入配置与随机填充 | Beetle、Hornet、Crab、Rock… |
| `NoVisual` | 没有独立贴图的默认花朵 | `NormalFlower`、`PlayerFlower` |
| `Internal` | 复合体节、召唤物、玩法内部实体、调试实体 | `*_body`、`Summoned*`、EOU 单元、`Dummy`、`Square`、`Garbage`、`Tomb` |

只有 `Spawnable` 会进入 schema 下拉与随机补足；新增生物时改这一处即可。

## 3. 协议

协议不变，仍是 `0x23/0x24/0x25 + 0xfd`。mob_pvp 额外使用集合节点：

```json
// schema
"collections":[{"path":"controller.entries","label":"生物","maxItems":32,
  "itemLabel":"{player|默认AI} · {mob} <{rarity}> {team}",
  "fields":[{"name":"player","type":"enum","source":"players"}, ...]}]

// state
"values":{"controller.entries":{"effective":"[{\"player\":\"alice\",...}]","source":"explicit"}},
"players":["alice","bob"]
```

- `effective` 是规范 JSON 字符串，客户端解析后渲染列表/子编辑界面。
- 玩家名单是动态数据，只在 state 下发；schema 不缓存名单。
- 面板的增删改都是本地草稿，**应用时整表提交**：`{path:"controller.entries", value:"<json>"}`。
- 子编辑界面提供“在地图上选点”：按 `room.map` 用 `loadMapResource` + `rasterizeMinimapTerrain`
  现渲目标地图的小地图缩略图，点击换算成地图像素写回 `x/y`；坐标仍可直接输入。
- 服务端对整表解析 + 逐项校验 + 跨字段校验，失败整单拒绝。

## 4. 运行时

- `CMobPvpController::OnActivate` 生成：先按 entries 顺序生成，再随机补足到 `max_mobs`。
- 每只生物：`CreateMob(type, world, pos, rarity)` → `MarkExpensive(true)` → `InsertEntity` → `SetTeam(team)`。
- 生成时记录与 entries 平行的身体句柄；热重载快照保存 `max_mobs` 与生成表，恢复时重新解析校验。
- **玩家附身**：玩家从等待房迁入时仍带默认花朵身体。世界 tick 结束、模拟屏障解除后，
  `IGameController::OnTickCompleted` 由 `CGameWorld::Tick` 调用；控制器按账号名匹配未被占用的条目，
  用 `CWorldTransfer::Possess` 把玩家换到对应生物上，并销毁遗留的默认花朵。
  不在 tick 内直接附身，是因为 `Possess` 要求非模拟帧、非迁移状态。

## 5. 尚未实现

| 项 | 说明 |
|---|---|
| 旁观 | 未分配/已死亡的玩家进入旁观队伍；死亡后的目标世界需要和现有“死亡回主世界重生”流程对齐 |
| 胜负 | 存活队伍判定、结算广播、回到等待房 |
