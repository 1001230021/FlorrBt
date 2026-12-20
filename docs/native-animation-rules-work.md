# 原生分件动画与玩法修正（2026-11-11，本轮已实现并验证）

**当前约束：用户已要求停止使用子代理；后续不得启动、恢复或派发子代理。**

本轮完成浏览器与服务端接线，Card 全套牌面继续暂缓。补充记录见 `native-animation-rules-20261111.md`。

当前授权：落实用户最近两轮完整修正，Card 牌面暂缓。保持 garden 及默认生态不变，不部署、提交、推送或重启用户正在玩的服务。保留菜单/死亡/触屏修复。备份：D:/VSProject/FlorrBt-backups/before-native-animation-rules-20261111-144219.zip。

## 最新覆盖规则

- SA 指 Soldier Ant，Roach max_velocity=SA×2.5，acceleration=SA×0.75。
- Chip、Dice、Domino 使用程序绘制。Chip 按用户截图 Common白蓝、Unusual红白、Rare蓝白、Epic绿白、Legendary黑白、Mythic紫白、Ultra黄白、Super灰白、Eternal橙白、Unique橙白、Primordial棕白，Expensive沿既有回退规则；luck对Chip闪避最多95%。
- Domino 两端各1–6，伤害=两端乘积×品质倍率（Common最大36），耐久不随点数改变。
- Dice每1秒决定一次随机伤害结果；35倍结果显示6点，否则随机点数。显示与伤害同一个服务端结果。
- Card牌面变化暂缓。

## 花瓣

Ankh只销毁传送，卸装仍视为破坏；PharaohCrown召唤SummonedMummy，数值保留、体型同SummonedBeetle；Crown与Pharaoh召唤在1tile内随机合法点，先潜地1秒再出土。Stick召唤黄色SummonedSandstorm，体型增长类似召唤甲虫且有界。

Fragment Unique改名Mjölnir。Sponge不可叠加但加载环绕、不吃攻击reach，显示储存伤害。Root恢复轨道、显示充能。Fang固定1血。Clay近圆程序轮廓、固定原配色、动态槽位大小。Jelly质量同品质Heavy×1.5。Peas/Blueberries/Grapes按实际副本数均分射向。Pearl持续攻击停留、停止攻击返航、超距只追回范围内；Pearl/Grapes不吃Lentil。机械与魔法导弹校正朝向、机械弹速÷4。MagicMissile/Stinger/Blueberries reload=0.1s，missile和blueberries无前摇。Poo不可叠加、不清已有有效索敌。Cutter/crown/goggles修正覆盖。Clover分<L、L、>L外观，区域难度使用正值约束下对数增量（luck10→+2.5，100→+5）。电网蓝色带点，蜘蛛减速减免但不免电伤。Laser径向朝外、保留SVG束、长度×1.5且判定一致。Coral拆原生分支。Powder逐粒布朗运动。Totem无碰撞、不吃攻击reach、显示层数。Monstera核查治疗实际倍率。花瓣/挂件/相关弹体统一assets/petals来源。

## 生物

新增全部生物重做部件动画，取消整图弹性；保留原生SVG（仅Cactus及用户指定Clay/Ghost轮廓、Chip/Dice/Domino程序几何例外）。明确body center/visual bounds/pivots/parts/z-order。Cactus单刺2倍且跨品质固定大小。蜈蚣/Leech从各自SVG拆正确body连续连接。Digger/Ghost脸不转、眼神/攻防表情共享模块；Ghost整体合成透明、边缘锚点缓慢旋转并局部布朗运动，边数有限增长；Basic数目同MechaFlower。Ghost中立默认防御避战，Epic以下仅逃跑，Epic起受击反击。DiverAnt眼镜固定头、翅膀后置绕根转。Roach按主体中心对齐；Fly修分件；Silverfish修尺寸。FireBurrow/Mound无碰撞、黄色无敌血条，Burrow更快放出SFA。Mantis弹体用原Peas单粒pea_missile.svg、后坐、按Wiki核对增伤Buff。Starfish无目标/低于半血飘动、回血到满才退出、随速度转动、不裁角。MechaCrab正确关节动作及激光。MechaWasp加载挂弹、左右±3π/2方向、弹速÷4；Hornet/Wasp弹体无视墙。HelBeetle传送圈红圈+五角星。玩家阵营Square/SummonedSandstorm无友方实体碰撞；Mummy同Beetle。左上×移该按钮组最右。

## 历史文件划分（子代理已停止，后续仅主代理工作）

parent负责Shared枚举/类型注册、通用碰撞、快照/协议接线、game.js与UI集成、区域幸运、测试装配和最终联调。花瓣server worker只写expansion_petals.cpp/.h、expansion_logic.h和指定petals_behavior.h。生物server worker只写expansion_mobs.cpp/.h、expansion_controller.cpp/.h及新增独立Buff模块，其他公用接口需协调。客户端生物worker负责entity_presentation.js及新rig模块/Cactus；客户端花瓣worker负责独立程序绘制/素材目录/卡片数据，不写game.js或entity_presentation.js。
