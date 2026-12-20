# Florr 内容扩展：实现约定与验收记录

当前状态：本轮实现与集成验证完成。修改尚未提交、推送或制作部署包。

改动前备份：`D:\VSProject\FlorrBt-backups\before-content-20261111-040240.zip`（原 HEAD `f27948c`）。

## 范围

本轮接入 48 种新花瓣、37 种主要生物，以及蜈蚣／水蛭所需的 5 种内部体节类型。旧内容编号保持不变；内部 EOU、萤火虫幼虫体节编号仍保留。客户端与服务端版本为 1.1.0。

用户追加决定：**保持现有生态不变，不把新生物加入 garden，不增加默认扩展世界**。`expansion.spawn.json` 仅作为未启用的独立配置保留；实体工厂、掉落与玩法已接入，不能把未启用配置宣称为默认自然生成。

明确暂缓：灵魂分裂、蠕虫及内脏、NPC（Trader／Oracle／Assembler／Crystal 等）、铀花瓣和铀桶。原有 Disc 的未实现状态不属于本轮新内容。

内容依据为上一轮 Wiki 缓存的具体数值与正文，再应用用户逐条修订。Wiki 编号不能作为 FBT 协议编号直接使用。

## 用户修订规则

| 内容 | 本轮约定 |
|---|---|
| Pearl | 与墙碰撞；最大飞行距离约一格地图 tile |
| Fang | 耐久固定 10G |
| Blood Stinger | 整组伤害随品质按 3 倍增长，再由已有机制分摊子瓣；每子瓣自伤为 `5 × 3^(level−1) / copies` |
| Clay | 传送位移也计入累计距离 |
| Bean | 检测半径 8 tiles |
| Salt | 不叠加 |
| Luck | 花朵属性，仅影响 Dice、Poker Chip 等概率花瓣；友方作用距离 2 tiles，不修改刷怪或掉落概率 |
| Lotus | 无耐久、无伤害、无碰撞，攻击不增加轨道距离 |
| Cotton／Rubber | Sponge 延迟结算仍经过吸收与护盾，不能绕过保护，也不重复入债 |
| Mecha Antennae | 视野为同品质 Antennae 的 95% |
| Electric Web | 速度倍率比 Web 高 0.05，上限为 1，即减速稍弱 |
| Ankh | 卸下也触发破坏；转图和宿主清理不能误当卸下 |
| Dark Mark | 传送与复活在模拟帧结束后提交；没有 Hel 时回当前世界；Hel 停留限制普通至 Super 为 5 分钟、Eternal 及以上为 1 小时 |
| Pharaoh Crown | 每秒召唤比王冠低 3 级的濒死绷带甲虫，最低 Common |
| Pharaoh Beetle | 濒死锁血时间与同品质绷带甲虫一致 |
| Nazar Beetle | 三次充能；按同品质邪眼护符充能；触发后 98% 减伤期间不消耗其他充能 |
| Nazar 减伤时间 | Super 0.5 秒、Eternal 1 秒、Unique 1 秒、Primordial 3 秒；其他品质，包括 Expensive，不启用 |
| Expensive（扩展／擴展） | 开放全部品质技能资格；基础属性倍率保持原值；Nazar 减伤是明确例外 |
| Tomb | 10% 召唤同品质绷带甲虫；服务端不保留尸体。按用户追加意见沿用客户端现有短暂消失效果，不增加专用留影协议 |

## 素材与动画

- 使用原生 SVG；素材清单记录来源与校验和，`tools/acquire_expansion_assets.mjs` 可复核和获取。
- 动画通过原 SVG 的拆层、旋转、位移与缩放完成，不用 GIF，不自行重画替代 sprite。
- Cactus mob 是用户指定的程序生成例外：直接提取原 SVG 的 10 条深色三角尖刺路径，保留填色、朝向、无描边与遮挡顺序。单根尖刺世界尺寸固定，品质增长增加数量；Common 身体也使用原 SVG 路径。未添加原图不存在的内部刺或斑点。
- Cutter 使用原 SVG 齿轮旋转；Unique Fragment 路由到 Mjölnir；Sandstorm 恢复为原始 `Mob_25.svg`。
- `SEntityPresentation` 保存动作、变体、序号、已用时间、持续时间和朝向。时间在 Begin 阶段推进一次，网络 format4 在原完整快照后追加 10 字节。Idle 结束状态也发送，避免客户端卡在旧动作。
- 没有重新加入移动预测或延迟补偿。

## 运行时结构

`CGameWorld` 仍唯一持有实体。新花瓣统一使用 `CExpansionPetal` 保存充能、随机数状态、延迟伤害、召唤租约和槽位代数；对应行为由注册表创建。王冠授予的 Basic 同样保留扩展实体身份。

伤害入口按阶段调用行为：前置减伤、延期、吸收、护盾、生命结算、实际损血回调。延迟付款不再次延期或重复扣护甲；吸血等效果依据实际扣血。击杀通知按完整来源句柄记录并只发出一次。

Sponge 在转图、密道等宿主仍存活的清理路径中，把未结算伤害交给 `CSpongeDebtState`，继续执行正常状态生命周期；卸装不能免除债务。这个状态也保存到热重载快照。Rubber 只放大碰撞产生的速度变化，身体压力多次迭代后统一放大一次。

新增生物使用独立控制器和运行态；特殊弹药保留 `CExpansionMissile` 派生身份。破甲、技能动作、弹药飞行和控制器状态纳入热重载。幽灵及其花瓣的快照可见性按观察者的护目镜能力判断。

白蚁丘由 `IWorldModule` 管理父世界、子世界、入口句柄和参与者会话，均包含代数。进入请求在所有世界结束本帧模拟后提交，关闭先迁回玩家再处理入口奖励。玩家实际模拟位置由 `GetWorld()` 表达，名义归属由 `GetAffiliationWorld()` 表达；沙盒背包和房间存活判断使用归属世界。子世界自身持有实体，入口不持有裸世界指针。

## 明确的 FBT 可调默认值

以下参数没有以“Wiki 精确数值”名义宣称：

| 参数 | 当前值／处理 |
|---|---|
| Poker Chip 幸运系数 | 每点 luck 增加 1 个百分点，基础成功率 90% |
| Dice 幸运系数 | 基础 5%，每点 luck 增加 4 个百分点 |
| Luck 组合 | 自身与 2 tiles 内同阵营花朵的有效 luck 相加 |
| Clay 充满距离 | 10 tiles |
| Laser 长度、实体接触伤害 | 0.5 tile、基础 5 |
| Monstera 半径／寿命 | 2 tiles／10 秒 |
| Mysterious Powder 感知半径 | 2 tiles |
| Mecha Missile 转速／索敌半径 | 2.5 rad/s／2 tiles |
| Jelly 单目标接触冷却 | 0.15 秒 |

花瓣几何、倍率默认值集中在 `expansion_petal_config`，便于游玩后调整。生物尚未实测的行为参数见 [生物调参记录](expansion-mob-tuning.md)，掉落资格和未启用的生成配置见 [内容获取说明](内容获取说明.md)。

## 验证

- 完整 CTest：4/4 测试组通过，共 **343/343 项 C++ 测试**（基础与协议 126、运行时 190、账户 21、传输 6）。
- 客户端子任务：12 组 Node 检查通过；浏览器检查原生 SVG 解码、主画布、完整图集与卡片。截图位于备份目录 `client-expansion-qa`。
- 独立 PlayAgent 0.4.1：168/168 测试通过，兼容 1.1.0/format4，动画观察进入训练 hook；协议为静态 vendor 副本，运行时不依赖本仓库。
- 隔离服务器与 PlayAgent 的真实 TCP 联调通过：注册、菜单不创建实体、开始游戏、Card 装备和 format4、Cactus 生成、输入、聊天及正常退出。
- 完整 Release 服务端构建成功；补齐本机 Jansson Release 依赖后，已消除 Debug/Release 运行库混用警告。
- 初次运行时回归暴露的问题均已修复并复测：Common 黄蜂手动技能、无效枚举用例、沙盒子世界进度身份和策略、Dark Mark 安全落点、Sponge 首次伤害属性发布；另补旧版拓扑迁移与父世界删除回归。
- Cactus 原路径几何、客户端扩展与 576 组卡片数值比对通过。浏览器对照截图：`D:\VSProject\FlorrBt-backups\client-expansion-qa\cactus-native-paths-comparison.jpg`。原 SVG／生成图在参考尺寸的平均通道差为 0.1873/255；单刺路径与固定尺寸另由几何测试验证。

日志保存在 `artifacts/content-server-verified-build.log`、`artifacts/content-final-ctest.log`、`artifacts/content-live-smoke-final.log`。本机隔离服务器已正常退出；未影响原有运行服务。

测试使用隔离 JSON 账号及离线装配，不写正式 MySQL 账号。部署与公网验收另行进行。
