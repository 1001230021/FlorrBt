扩展生物行为调参记录（2026-11-11）

本文记录当前服务端实现中，资料未提供精确值、仅提供定性描述，或借用现有服务器配置的参数。**这些是本项目的实现默认值，不是经验证的 wiki 精确数值。** 正文中的“约”“较快”“大量”“有概率”等描述不能证明下表中的具体数字。

本次只新增此文档，不修改 C++、配置、掉落表或自然刷新文件。父任务已接入的 Mount 生命周期、热重载与回归保持不变。参数清单依据记录时的源码；运行配置可能覆盖其中引用的 `game_config` 值。

本地研究依据为 `D:/VSProject/FlorrResearch-20261110/` 下的 `details.json`、`catalog.json`、`design-notes.json`、`deliverable/numeric-reference.json`。已从卡片读取的普通生命、伤害、护甲不逐项重列；缺失品质的外推方式另列于末尾。

**源码定位与单位**

表格中的文件代号与函数名共同定位实现，不依赖容易变化的行号。

| 代号 | 源码文件 |
|---|---|
| E | [entities/expansion_mobs.cpp](../src/Server/Game/entities/expansion_mobs.cpp) |
| H | [entities/expansion_mobs.h](../src/Server/Game/entities/expansion_mobs.h) |
| C | [controllers/expansion_controller.cpp](../src/Server/Game/controllers/expansion_controller.cpp) |
| R | [controllers/expansion_rules.h](../src/Server/Game/controllers/expansion_rules.h) |
| T | [controllers/termite_mound_controller.cpp](../src/Server/Game/controllers/termite_mound/termite_mound_controller.cpp) |
| TH | [controllers/termite_mound_controller.h](../src/Server/Game/controllers/termite_mound/termite_mound_controller.h) |
| G | [Shared/game_config.h](../src/Shared/game_config.h) |

- 时间均为模拟时间，单位秒；不是帧数。表中冷却的起算点按函数说明区分，不能直接当作两次命中的间隔。
- `WU(x)` 表示 `game_config::WorldUnits(x)`；当前 `world_unit_scale = 2`，所以 `WU(220) = 440` 个世界坐标单位。没有经过 `WU` 的裸距离常数按原值使用，不额外乘二，也不等同于 tile 数。
- `L = GetLevel(实际品质)`，`D = 3^(L−1)`；技能资格经 `SupportsMobSkillAtLeast`/实体 `IsExpensive()` 判定，数值按实际品质。`R` 表示有关实体的实际半径，`Hmax` 表示其最大生命。
- `V = default_max_velocity`，当前配置初值为 `WU(75) = 150` 世界坐标单位/秒。下列基础速度还可能受状态、地形和携带规则影响。

**移动、体型与分节几何：实现默认值**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 普通扩展生物基础移动上限 | `V`，当前 150 世界坐标单位/秒 | E：`ExpansionStats`；没有单独分支的类型沿用该值，不代表各物种原版速度相同 |
| 基础加速度 | `default_acceleration × mob_acceleration_multiplier`，当前 `WU(150) × 1.5 = 450` 世界坐标单位/秒² | E：`ExpansionStats`；沿用 G 中配置 |
| 基础索敌范围 | `default_horizon × L^mob_horizon_scale_exp`，当前 `512 × L^1.25` 世界坐标单位 | E：`ExpansionStats`；沿用配置，并非逐物种测得 |
| 基础半径、质量 | 半径 `WU(18) × GetMobRadiusScaleForLevel(L)`；质量 `10 × GetMobMassScaleForLevel(L)` 个引擎质量单位，之后仍经过原型的公共质量倍率 | E：`ExpansionStats`、`RegisterExpansion`；借用甲虫基础值，质量单位不是千克 |
| 胡蜂、冥界胡蜂、机械胡蜂半径 | `0.8 × mob_hornet_radius × 品质半径倍率`；Common 初值 25.6 世界坐标单位 | E：`ExpansionStats`；“比黄蜂小”的具体 0.8 倍是实现选择 |
| 垃圾袋、火蚁穴、白蚁丘半径 | 上述普通基础半径再乘 `2` | E：`ExpansionStats` |
| 蟑螂速度 | 满血上限 `3V`；实际速度系数 `0.15 + 0.85 × clamp(当前生命/Hmax, 0, 1)`；满血初值 450、趋近零血时 67.5 世界坐标单位/秒 | E：`ExpansionStats`、`MoveTowards`；R：`RoachSpeedFactor`。最低 15% 和线性曲线均为实现默认 |
| 沙漠蜈蚣、水蛭、苍蝇速度 | 分别 `2.5V`、`3V`、`1.3V`，初值分别 375、450、195 世界坐标单位/秒 | E：`ExpansionStats`；资料仅支持快慢关系，不证明这些倍率 |
| 冥界蜈蚣速度 | `1.2V`，初值 180 世界坐标单位/秒 | E：`ExpansionStats` |
| 冥界／机械蜘蛛速度 | `1.2 × mob_spider_max_velocity`，初值 `1.2 × WU(86) = 206.4` 世界坐标单位/秒 | E：`ExpansionStats` |
| 冥界甲虫速度随品质下降 | `V × 1.8 / (1 + 0.08 × (L−1))` | E：`ExpansionStats`；具体曲线未由资料给出 |
| 挖掘者、幽灵速度 | `0.6V`，初值 90 世界坐标单位/秒 | E：`ExpansionStats` |
| 正方形移动、旋转 | 移动 `0.2V`，初值 30 世界坐标单位/秒；旋转 `0.2` 弧度/秒 | E：`ExpansionStats`、`OnTickActions` |
| 仙人掌、灌木体型采样 | 分别均匀采样 `[1, 1.5]`、`[1, 2]` 倍半径，同时将最低卡片生命乘同一倍率 | E：`RegisterExpansion`、`SetInitialSize`；卡片给出了生命区间，均匀采样及半径与生命线性对应是实现选择 |
| 海绵体型采样 | 均匀采样 `[0.7, 2]` 倍半径，生命不随该采样变化 | E：`RegisterExpansion`、`SetInitialSize`；具体半径区间未确认 |
| 长蜈蚣概率 | 每次决定组装长度时 `0.001 = 0.1%`，选择 49 个身体段；通常 9 个身体段，另有头部 | E：`RegisterExpansion`；资料提到 10／50 节及极低概率，**0.1% 不是资料精确概率** |
| 水蛭节数 | 9 个身体段加头部，共 10 节 | E：`RegisterExpansion`；此具体数量为实现默认 |
| 分节中心间距、关节角限制 | 间距 `1.7 × min(相邻半径)`；相邻方向最大偏转 `0.8` 弧度，约 45.8° | E：`RegisterExpansion`；0.8 是几何角度限制，不是弧度/秒 |

仙人掌没有逐根尖刺服务端实体。上述身体半径与生命参数不控制客户端尖刺数量；固定尖刺世界尺寸属于用户指定的表现规则。

**索敌、逃跑与推袋：实现默认值**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 远程环绕距离 | 双方半径之和再加 `WU(220) = 440` 世界坐标单位 | C：`OnTick`；适用于蝎子、螳螂、胡蜂系列和机械螃蟹的远程分支 |
| 远程环绕径向纠偏 | `(当前距离−期望距离)/期望距离` 限于 `[-1, 1]`，与单位切向向量组合 | C：`OnTick`；无量纲权重，未测得原版曲线 |
| 被动生物受击逃跑 | `4` 秒 | C：`OnDamaged`；用于飞蛾、正方形及低品质普通／沙漠蜈蚣的被动分支 |
| 蠹虫丢袋后逃跑 | `4` 秒，随后允许保持敌对 | C：`OnTick` |
| 蠹虫从未推袋时的逃避 | 有目标时每帧将逃跑计时至少补到 `0.1` 秒 | C：`OnTick`；当前效果是持续逃避，不能解读为只逃跑 0.1 秒 |
| 蠹虫认领垃圾袋接近余量 | 双方半径之和再加 `2` 个世界坐标单位 | C：`OnTick`；这里是裸常数，不是 `WU(2)` |
| 推袋位置、转向 | 袋中心位于前方 `0.9 × 双方半径之和`；转向最多 `2` 弧度/秒 | E：`OnTickConstraints`、`MoveTowards`；位移仍检查扫掠墙碰撞 |
| 苍蝇与垃圾袋距离限制 | `max(6 × 垃圾袋半径, WU(600))`，后项当前为 1200 世界坐标单位 | C：`OnTick`；自身或目标离袋过远都会触发返回 |
| 特殊技能轮换门槛 | 累计成功发起至少 `5` 次普通攻击后尝试特殊技能；无可抓取友军时推进轮次 | C：`OnActions`；实际施放还受冷却、目标和忙碌状态限制 |

**预摇、弹道与特殊技能：实现默认值及配置借用**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 通用预摇 | `0.5` 秒；机械蜘蛛为 `1.5` 秒；冥界甲虫为 `1` 秒 | E：`TryCastSkill`、`TryCastMissileInDirection`；扇贝半秒预瞄有本地正文依据，其他具体时长不应混同为测量结果 |
| 特殊技能初始等待 | `12` 秒 | H：`CExpansionMob::m_special_cooldown` |
| 普通／冥界胡蜂借用黄蜂特殊动作的冷却 | 成功开始特殊动作时设为 `12` 秒 | E：`TryCastSkill`；具体动作内阶段另沿用 `CHornetSkillActions` 和 G 中旧配置 |
| 普通发射后的冷却 | 螳螂 `3` 秒；胡蜂系列 `1.5` 秒；蝎子 `5` 秒 | E：`FinishAbility`；蝎子正文虽提及五秒周期，当前代码把五秒放在发射后的冷却，后面还会叠加预摇，需实机核对 |
| 弹速 | `mob_hornet_missile_speed × (1 + 0.1L)`，当前配置基值为 `4V = 600` 世界坐标单位/秒，Common 弹速为 660 | E：`FireVolley`；借用黄蜂基值，但 `0.1L` 是此实现自己的系数 |
| 预判飞行时间 | 到目标中心的距离除以 `mob_hornet_missile_speed`，分母至少为 `1` 世界坐标单位/秒 | E：`TryCastSkill`；目前未计入上行弹速公式的 `1 + 0.1L` 系数 |
| 多弹相邻方向间隔 | `0.16` 弧度，约 9.17° | E：`FireVolley`；螳螂三弹、冥界胡蜂五弹围绕瞄准方向展开 |
| 弹体半径 | `max(WU(3), 0.16 × 发射者半径)`，下限当前为 6 世界坐标单位 | E：`FireVolley` |
| 弹体寿命 | 珍珠 `12` 秒；其他普通发射物沿用 `default_missile_lifetime`，当前初值 `5` 秒 | E：`FireVolley`；这是生存时间，不是保证的飞行距离 |
| 胡蜂刺的 S 形轨迹 | 横向速度振幅为主速度的 `0.35` 倍；正弦相位角速度 `7` 弧度/秒，周期约 0.898 秒 | E：`CExpansionMissile::OnTickMotion`；35% 是横向速度比例，不是位置振幅 |
| 机械导弹重新索敌范围 | `WU(1000) = 2000` 世界坐标单位 | E：`CExpansionMissile::OnTickMotion`；仅失去有效目标时重选；发射者死亡后不再制导 |
| 机械导弹最大转速 | `2` 弧度/秒 | E：`CExpansionMissile::OnTickMotion` |
| 冥界甲虫传送落点采样 | 围绕目标每 `π/6` 弧度检查一次，共最多 `12` 个候选；距目标中心为双方半径之和 | E：`TryCastSkill`；候选需无墙阻挡，施放时再次检查预警落点 |
| 冥界甲虫传送冷却 | 释放后 `10` 秒；预警 `1` 秒 | E：`FinishAbility`、`TryCastSkill`；正文仅有近似时长；连续可施放时两次释放之间还包含下次一秒预摇 |
| 机械胡蜂环射细分 | 每圈 `12` 个方向，方向步长 `π/6` 弧度；每 `1/12` 秒发一枚，总计 `36` 枚 | E：`OnTickActions`；三圈有正文依据，12 个方向和约三秒执行时长是实现选择 |
| 机械胡蜂环射冷却 | 开始环射阶段时设为 `15` 秒；环射完成另设普通攻击冷却 `2` 秒 | E：`FinishAbility`、`OnTickActions`；两个计时不是首尾相加的同一冷却 |
| 机械胡蜂召唤技能 | 每次尝试召唤 `4` 只 Ultra 机械胡蜂，随后特殊冷却 `20` 秒 | E：`FinishAbility`；正文没有给出此精确数量与冷却 |

离散帧调度可能让实际间隔多出一个模拟步长。当前简单发射分支若没有其他阻塞，释放间隔大致为“发射后冷却 + 下次预摇”：螳螂约 3.5 秒、胡蜂约 2 秒、可反复发射的蝎子约 5.5 秒。此处描述实现时序，不宣称这些是 wiki 周期。

**防御、恢复、吸附与区域攻击：实现默认值**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 扇贝护盾容量、恢复 | 初始容量 `1 × Hmax`；没有有效目标时按 `0.1 × Hmax/秒` 恢复 | E：构造函数、`OnTickActions`；资料说明有护盾及脱战恢复，未给出这些精确系数 |
| 扇贝冲刺 | 速度为自身最终移动上限的 `3` 倍，冲刺阶段 `0.25` 秒 | E：`OnTickMotion`、`FinishAbility` |
| 扇贝冲刺冷却、召回占用 | 发射后冷却 `0.5` 秒，加下次 `0.5` 秒预瞄；珍珠召回阶段占用 `1` 秒 | E：`FinishAbility`；四发后召回是正文行为，冲刺持续时间、倍速和召回占用是实现选择 |
| 海星恢复速率 | `0.1 × Hmax/秒`，再乘反治疗状态的实际系数 | E：`OnTickActions`、`HealAmount`；半血逃跑是正文条件，10%/秒未被资料精确给出 |
| 挖掘者自耗生命 | 每秒损失 `Hmax/120`；满血且没有其他损益时约 120 秒耗尽 | E：`OnTickActions`；资料仅描述持续扣血 |
| 沙漠蜈蚣潜地循环 | 初始地面计时 `6` 秒；地下 `3` 秒、地面 `6` 秒循环 | H：`m_burrow_timer`；E：`OnTickActions`；资料未给出这些时长 |
| 水蛭抓取 | 接触时通过 attack／skill 自身黏附，不拉动或减速宿主。水蛭平滑靠近宿主表面，系数为 4/s、每次最多 0.225；挣脱余量为自身半径的 1.5 倍，脱离后不瞬移追随 | U：2026-11-15 用户改为水蛭自己黏上去；E：`TryLeechGrab`、`HoldLeechGrab`，具体跟随强度为实现初值 |
| 水蛭吸血 | 基准接触 DPS 的 1/2，以固定 tick 脉冲造成普通伤害；回复实际扣除的生命量，受生命上限和反治疗影响 | U：2026-11-15；E：`TickLeech`、`HealAmount`；默认每 tick 三次接触、20 tick/s，Common 吸血基础 DPS 为 300，未扣目标护甲 |
| 大蜘蛛网范围 | `max(6 × 蜘蛛半径, WU(350))`，下限当前为 700 世界坐标单位 | E：`FinishAbility` |
| 大网冷却与资格 | 释放后 `12` 秒；当前最低资格为 Super，Expensive 标记解锁共享技能，数值按实际品质 | E：`FinishAbility`、`CanCastSkill`；具体周期与门槛是当前实现选择 |
| 路径小网首次延迟 | 有有效目标期间累计 `6` 秒 | H：`m_burrow_timer`；E：`OnTickActions`；这里复用了同一个计时字段的初值 |
| 路径小网后续间隔、半径 | 间隔 `max(0.1 秒, mob_spider_web_interval)`，当前初值 1 秒；半径为蜘蛛自身半径 | E：`OnTickActions`；沿用普通蜘蛛配置 |
| 网寿命与减速配置 | 寿命 `6` 秒；施加间隔 `0.1` 秒；减速状态时长 `0.35` 秒；期望速度倍率 `0.75` | E：`SpawnWeb`；G：`mob_spider_web_*`；沿用已有网实现，实际减速仍受既有质量规则影响 |
| 机械电网伤害率 | `30D` 点生命/秒 | E：`TickElectricWebs`；将机械蜘蛛接触电伤基值用作电网每秒伤害是实现选择，不能把接触伤害卡片当成电网 DPS 证据 |
| 冥界／机械蜘蛛接触特殊效果采样 | `0.5` 秒一次；粗查范围为自身半径加 `WU(150) = 300` 世界坐标单位，随后仍要求真实圆形接触 | E：`TickContacts`；粗查扩展量不是攻击距离 |
| 机械蜘蛛接触电伤结算 | 每次采样 `30D × 0.5` 点生命 | E：`TickContacts`；将接触电伤按上述步长结算是实现选择 |
| 机械螃蟹激光长度 | `min(最终索敌范围, WU(650))`，后项当前为 1300 世界坐标单位 | E：`TickContacts`；实际命中还检查墙遮挡 |
| 激光半宽 | 命中判定在线段垂距上加 `WU(4) = 8` 世界坐标单位，另加目标自身半径 | E：`TickContacts`；不是视觉 sprite 宽度 |

**召唤、入口和白蚁丘：实现默认值**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 普通召唤落点尝试 | 最多 `12` 个随机方向；候选距离为 `1.05 × 召唤者与子体半径之和` | E：`SpawnChild`；无合适外围点时，如果中心无墙则回退中心 |
| 火蚁穴内容物 | 初始 `10` 只火兵蚁；成功生成时交替同品质与低一档，通常各 5 只；Common 会向下封底 | E：构造函数、`TickSummons`；数量和比例为实现选择 |
| 火蚁穴放出间隔 | 每次尝试间隔 `0.6` 秒，成功才扣减内容物数量 | E：`TickSummons` |
| 火蚁穴缩小曲线 | `基础半径 × (0.35 + 0.65 × 剩余库存/10)`，放空后剩基础半径的 35% | E：`TickSummons`；库存指尚未放出的数量，不是场上存活数量 |
| 灌木召唤 | 有目标且满足 Super 技能资格时，每 `12` 秒尝试各生成 1 只 Ultra 螳螂、叶虫、萤火虫、白兵蚁，共 4 只 | E：`TickSummons`；种类有正文依据，数量和周期未精确确认；当前没有独立存活只数上限 |
| 垃圾袋死亡出苍蝇概率 | `0.1 = 10%`，同品质 1 只 | E：`OnBeforeRemoved`；正文只写“有概率”，此 10% 是默认值；与用户指定的 Tomb 10% 不是同一来源 |
| 垃圾袋首领召唤上限 | 当前没有单独的存活只数上限，仍受世界实体容量约束 | E：`TickSummons`；不能据此声称原版无限召唤，资料上限尚未确认 |
| 白蚁丘入口检测间隔 | `1` 秒 | E：`OnTickActions`；只排队进入请求，迁移由父挂载层完成 |
| 白蚁丘战斗超时 | 群落成功生成后累计 `300` 秒 | TH：`m_timer`；T：`OnTick`；超时且未清空时请求 `completed=false`；不等同于父挂载层的无人超时 |
| 白蚁丘初始群落 | 计划 41 只：1 只白蚁主宰者、24 只白兵蚁、16 只白工蚁，使用入口品质 | T：`SpawnColony`；放置失败会跳过，实际数量可能少于 41 |
| 白蚁丘敌人放置 | 每只最多 `80` 次尝试；中心坐标采样于地图宽／高各自 `[12%, 88%]` 区间；避开地图中心 `180` 世界坐标单位半径 | T：`SpawnColony`；180 是未经过 WU 的裸距离 |
| 白蚁丘玩家落点搜索 | 从地图中心检查 12 个环，环号 0～11；径向间隔 `48` 世界坐标单位，每环 8 个方向，角间隔 `π/4` 弧度；最大搜索半径 528 | T：`SelectPlayerSpawn`；最多 96 次候选检查，中心候选有重复 |
| 内容物贡献转记阈值 | 对单只内容物累计伤害达到其最大生命的 `5%` | E：`CreditChildDamage`；T：`OnMobDefeated`。这是入口／挖掘者参与资格转记策略，不能当作全品质通用 wiki 掉落门槛，也不修改掉落概率表 |

垃圾袋普通 10 秒一只、最多 4 只，首领一秒一只，以及 Pharaoh 一秒召唤一次等行为已有本地正文依据；仍应区分正文描述与实际帧调度，本文不据此宣称原版计时精确无误。

**幽灵与短暂表现参数：实现默认值**

| 参数 | 当前值及单位 | 源码／说明 |
|---|---|---|
| 幽灵花瓣旋转 | `1.4` 弧度/秒 | E：`CExpansionMissile::OnTickMotion` |
| 幽灵轨道距离 | 幽灵半径再加 `default_petal_neutral_reach × 1.6`（攻击）或 `× 0.55`（防御）；当前额外距离分别为 25.6、8.8 世界坐标单位 | E：`CExpansionMissile::OnTickMotion`；不是轨道总半径 |
| 幽灵补瓣 | 间隔 `2` 秒，单次补齐缺失副本；初次可立即生成 | E：`TickGhostPetals`、`TickSummons` |
| 幽灵模拟 Basic 半径、耐久 | 半径 `WU(10) = 20` 世界坐标单位；耐久 `5D` 点 | E：`TickGhostPetals`；当前使用独立导弹实体模拟，不意味着与完整 Basic 花瓣统计严格等价 |
| 幽灵花瓣名义寿命 | 构造值 `3600` 秒，但正常轨道运动每帧重置 `m_age` | E：`TickGhostPetals`、`CExpansionMissile::OnTickMotion`；不能据该构造值宣称一小时后必定消失，实际还受宿主与耐久清理规则控制 |
| 普通发射动作提示 | `0.2` 秒 | E：`FireVolley`；只控制 presentation，不是伤害窗口 |
| 扇贝受击护盾提示 | `0.15` 秒 | E：`OnTakeDamage`；不决定护盾生效时长 |
| 传送／取消传送后提示 | `0.3` 秒 | E：`FinishAbility`；不等同于额外不可操作时间 |
| 大网释放提示 | `0.4` 秒 | E：`FinishAbility` |
| 召唤提示 | Pharaoh `0.2` 秒、垃圾袋 `0.3` 秒、火蚁穴 `0.35` 秒、灌木 `0.6` 秒、机械胡蜂 `0.5` 秒 | E：`TickSummons`、`FinishAbility`；这些提示不等同于召唤冷却 |
| 激光动作提示刷新 | 每 `0.25` 秒刷新一个 `0.3` 秒提示 | E：`TickContacts`；激光伤害仍按实际 `dt` 结算，不是每 0.25 秒结算一次 |
| 浮出与入口传送提示 | `0.5` 秒 | E：`OnTickActions`、`CExpansionBodyMob::OnTickActions` |

持续吸血、恢复、攻击／防御及体节潜地可用 `duration=0` 的持续 presentation，由相应状态退出显式结束；零秒不是立即失效。客户端继续使用原生 SVG，本文没有新增视觉素材或改变 Cactus 例外。

**资料缺项的数值补齐策略**

| 缺项 | 当前处理 | 源码 |
|---|---|---|
| Eternal 普通卡片缺失 | 使用 Unique 对应的第九档生命、伤害、护甲 | E：`expansion_cards`、`ExpansionStats`；这是本项目的同档回退，不是已确认 Eternal 卡片 |
| Primordial 卡片缺失 | 以第九档为基准：生命乘 `GetMobHealthScaleForLevel(L) / GetMobHealthScaleForLevel(9)`；伤害乘 `3^(L−9)`；护甲保留第九档 | E：`ExpansionStats`；明确属于外推 |
| 火蚁穴、白蚁丘缺少普通战斗数值 | 初始化生命 100 点、伤害 0 点、护甲 1 点；入口走专门的内容物／子世界完成逻辑，普通伤害路径不削减入口生命 | E：`expansion_cards`、`OnTakeDamage`、`TickSummons`、`OnMountedWorldClosed`；这些初始化值不是原版生命测量结果 |

**明确约束，不作为猜测参数调节**

- 用户指定：Expensive 实例持有实际品质（默认 Common）与 Expensive 标记；标记解锁所有技能，属性按实际品质；Nazar 守护明确排除 Expensive 与 Ultra 及以下。
- 用户指定：Nazar 三次充能、守护期间锁定其他充能、98% 减伤；Super／Eternal／Unique／Primordial 守护时间分别为 0.5／1／1／3 秒。同品质冷却沿用邪眼护符实现曲线 `60 × 0.7^(L−1)` 秒，位于 R：`StartNazarGuard`，不是另造一张冷却表。
- 用户指定：Tomb 仅有 10% 概率召唤同品质 BandageBeetle，服务端不留尸体；不要将该确定要求与垃圾袋的默认 10% 混淆。
- 用户指定：Pharaoh 死亡锁定与同品质普通 Bandage 一致，并且只能触发一次。时长通过 `GetBandageUndeadDuration(实际品质)` 取得，不在扩展实现中另设持续时间。
- 分节语义固定：蜈蚣逐节生命，水蛭共享根生命；水蛭身体不独立掉落。调节链条几何时不能改变这些规则。

以上清单用于后续实机对照和集中调参。修改数值时应同步更新对应行，尤其注明起算点、单位以及是否受运行配置覆盖；当前文档不表示这些默认值已通过原版逐帧测量。
