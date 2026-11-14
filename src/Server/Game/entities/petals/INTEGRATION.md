# 扩展花瓣运行时契约

减伤接口已经定义在 **petal.h 的 CPetalBehavior**（不要重复声明）：

```cpp
enum class EPetalDamageStage { BeforeMitigation, Absorb, Defer, AfterDamage };
EPetalDamageStage GetFlowerDamageStage() const;
int GetFlowerDamagePriority() const;
EDamageType GetPetalDamageType(const CPetal*) const;
void OnPetalDamageDealt(CPetal*, ERarity, CFlower*, CEntity*, float actualDamage, EDamageType);
void OnFlowerKilledEntity(CPetal*, ERarity, CFlower*, CEntity*);
```

原有 OnFlowerTakeDamage 参数保持不变，按 BeforeMitigation→Defer→Absorb→护盾/HP→AfterDamage 调用，同阶段优先级升序。AfterDamage 使用实际生命损失；Sponge 释放跳过 Defer 和 Salt 的反射，但仍进入 Absorb 和护盾。Talisman 闪避先执行（priority=-100），未闪避的伤害才消耗 Nazar 充能（priority=100）；Rubber/Lotus 先于 Cotton。有效花瓣判断用 `!IsDead()`，不要用 `Health()>0`，Lotus/Root/Sponge 等功能花瓣面板耐久为零。

当前 expansion_petals.cpp 调用父侧接口：

```cpp
float CFlower::EffectivePetalLuck() const;
void CFlower::GrantShield(float);
void CFlower::ApplyDeferredDamage(float, CEntity*, EDamageType);
bool CFlower::TryCompleteDarkMark(CPlayerFlower&, ERarity);
```

DarkMark 请求只改变角色所在世界，Hel 不存在时回当前世界一次。伤害归属使用 `GetExpansionPetalDamageOwner(petal)`，尤其王冠授予的 Basic。普通伤害护甲减去 `GetExpansionArmorReduction(target)`，允许负护甲。幽灵可见性和可攻击性可调用 `CanFlowerAffectGhost(flower, ghostRarity)`。

BodyGeometry 记录花朵碰撞前速度，在所有压力迭代结束后调用一次 `AmplifyExpansionFlowerKnockback(CFlower&, Vector2f velocity_before_contact)`，只放大总速度变化，避免每次迭代重复放大。独立投射物物理接触另行调用。Rubber 此部分独立于伤害钩子，避免被 Sponge 还款反复触发。

DestroyPetalEntities 中先 MarkForDestroy(OwnerRemoved)，再 NotifyCleared；确保 Ankh 不把转图当卸装，Sponge 不把转图当清算。CPetalSlot 已修复 Replaced 的顺序。

Sponge 因 OwnerRemoved 清理而宿主仍存活时，将剩余账本移入 CSpongeDebtState（不会免债）；死亡或真正移除宿主不移交。普通卸装仍立即清算。独立状态沿正常 TickStates 结算，并调用同一个 ApplyDeferredDamage，重新装备 Sponge 不会再次延期，Cotton/Rubber/护盾仍有效。状态以 EStateType::None 注册，快照键 state.sponge_debt，debt_runtime 子节点调用 CaptureSnapshot/RestoreSnapshot，父层同时保存常规 rarity/timer。Debts() 提供只读账本；RemapTransferredReferences 处理完整攻击者句柄。

Sponge 加载完成通过 CCombatEventScope/Touch 发布生命倍率，避免第一笔债务引用旧的最大生命、到伤害事件末尾才将 HP 和债务折半。嵌套事件仍由外层统一提交。

热重载：保存每个槽位 GetLifecycleEpoch()，恢复 RestoreLifecycleEpoch(uint64_t)。保存 CExpansionPetal 的一个子对象并调用 CaptureExpansionRuntime(CSnapshotWriter&)，恢复 RestoreExpansionRuntime(const CSnapshotReader&, string&)。通用 CPetal/CThrownPetal 字段照常保存。**王冠附赠 Basic 也必须创建 CExpansionPetal**：不能只根据 petal_type=Basic 创建普通 CPetal；使用 expansion 节点判断派生类。

CBurArmorState 是 EStateType::None 的独立状态类：保存 reduction、m_timer、m_rarity，用相同构造函数恢复。未让破甲改写基础属性。

运行时子对象保存：phase、charges、generation、roll_a/b、action_timer、pulse_timer、poison_budget、distance、伤害/耐久倍率、input_latched、completed、initialized、previous_flower_pos、placed_pos、placed_world/damage_owner/lease_owner 完整句柄、random_state、slot_epoch、debts(amount/seconds/type/attacker/nonlethal/max_health_reference)、summons(entity/seconds)、hit_cooldowns(entity/seconds)、healing_stacks、granted_petals。

expansion_petals.cpp 已加入 CMake 与 Visual Studio 构建目标。独立逻辑测试为 tests/test_expansion_petal_logic.cpp，服务端测试为 tests/test_expansion_petals_server.cpp。

待实测系数集中在 expansion_petal_config（Chip 幸运、Clay 充满距离、Laser 长度/本体碰撞伤害、Monstera 半径/寿命、Powder 感知半径）；Dice 暴击公式明确为 5% + luck*4%，Chip 默认 90% + luck*1%，二者只使用 EffectivePetalLuck，不影响自然刷新与掉落。

RegisterExpansionPetals 在启动配置命令执行前注册配置项：expansion_chip_luck_bonus_per_point、expansion_clay_full_distance_tiles、expansion_laser_length_tiles、expansion_laser_body_damage、expansion_monstera_radius_tiles、expansion_monstera_lifetime、expansion_powder_threat_radius_tiles。现有配置快照可直接保存，拒绝负值及非有限数值。

另有 expansion_mecha_antennae_fov_factor=0.95、expansion_electric_web_slow_relief=0.05、expansion_mecha_missile_turn_speed=2.5（弧度/秒）、expansion_mecha_missile_target_tiles=2、expansion_jelly_contact_cooldown=0.15（秒）。弹丸寿命/速度/未发射倍率使用既有 missile 配置。

几何与移动采用实现默认：王冠作用半径 max(2 格, 花朵视野)、Shell/DarkMark 搜寻半径 1 格、Pearl/Ankh 投掷初速 1.5 格/秒并在 0.4 秒减速、Laser 半宽 WorldUnits(3)、Clay 碰撞半径按增伤倍率平方根增长、Monstera 治疗随距离线性衰减。它们是参考资料缺少精确量值时选用的默认，不宣称与原版实测轨迹一致。

其他运动默认：树枝召唤物前导 0.6 格，横向摆幅为防御 0.05/攻击 0.9/中立 0.4 格，相位每秒增加 2 弧度、追踪增益 2；Shell 吸引曲线 0.3 秒，DarkMark 追踪增益 12；Pearl 召回使用普通轨道增益两倍；王冠每 0.25 秒刷新授予范围。普通投射物默认值复用既有 missile 配置，场地电网状态每 0.25 秒施加 0.3 秒减速，保证相邻脉冲连续。

验证：独立逻辑测试通过，20 项花瓣运行时用例包含在完整的 190/190 服务端回归中。花瓣侧没有新增 MarkUnsupported。Rubber 实际碰撞放大和导弹／花粉反击已接入统一伤害路径。ExpansionRubberWorldBodyContactsAmplifyOnceAfterAllPressurePasses 通过 CGameWorld::Tick 验证 1/3/8 次压力迭代、Common/Rare 的 1.3/1.9 倍效果、卸装恢复，以及放大不反馈到相邻生物速度。Sponge 回归覆盖首笔伤害的生命倍率发布、真实最大生命变化、OwnerRemoved／密道债务保留、死亡不移交、状态快照／句柄迁移以及非致死标志。
