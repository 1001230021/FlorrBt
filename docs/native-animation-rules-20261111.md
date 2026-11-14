# 花瓣规则与原生分件动画修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-native-animation-rules-20261111-144219.zip`。

用户本轮明确停止子代理；停止请求后未恢复或新建子代理。保留此前工作区修改，没有提交、推送、部署或重启正在运行的服务。

## 本轮实现

- Chip、Dice、Domino 程序绘制。Chip 六块矩形镶边和内虚线按参考图构造，逐品质配色，Primordial 棕白；闪避上限 95%。Dice 每秒保存一次实际倍率和点数，35 倍时六点，普通结果随机点数。Domino 两端 1–6，乘积乘品质倍率决定伤害，点数不改变耐久。Card 保留现有玩法和倍率提示，全套牌面暂缓。
- 花瓣、装备和相关弹体切换到 `web/assets/petals`。材质别名、身体与装备边界、导弹原图朝向由目录模块定义。Unique Fragment 显示 Mjölnir／雷神之锤。
- Ankh 加载后保留静止锚点，攻击切换不参与传送；破坏或卸装触发一次，宿主清理不误触。Pearl 持续攻击时停留、松开后归轨，超距只追回一格范围。Pearl/Grapes 不走 Lentil 吸附。
- Sponge/Root 恢复实际轨道，Sponge/Totem 不受攻击 reach 增加；显示储存伤害、充能与层数。不可破坏的零耐久花瓣加载后显示完整状态。Clay 使用固定原配色的近圆随机轮廓，槽位大小随实际成长变化。
- Fang 固定 1 血，Jelly 质量按同品质 Heavy ×1.5；Peas/Grapes/Blueberries 按实际子瓣数量均分射向。Blueberries 电伤；指定快速重载花瓣和无前摇导弹规则同步至客户端资料。
- Poo 不可堆叠，隐蔽只限制新索敌，不缩短已有目标保留距离。Electric Web 蓝色网，蜘蛛减速免疫与电伤分开结算。Laser 径向向外，原生红束与服务端共享束长，默认长度扩大 1.5 倍。Coral 用明确分支编号选择原 SVG 子路径；Powder 逐粒有界连续运动。Monstera 补齐施放者治疗倍率与受疗结算路径。
- Clover 原生叶片组成三级外观；区域只汇总实际处于本世界、本区域的玩家自身幸运。难度增量为 `2.5*ln(1+0.8*luck)/ln(9)`，10 对应 +2.5、100 对应 +5，刷怪最终难度保持正值。
- 新增明确身份 Summoned Mummy（89）和 Summoned Sandstorm（90）。Crown 召唤前者，保留原数值、体型取召唤甲虫；Crown/Pharaoh 在一格内随机合法位置生成并潜地一秒后出土。Stick 召唤黄色、有限体型增长的后者。玩家召唤 Square/Sandstorm 取消队内碰撞，Mummy 沿用甲虫召唤规则。
- Roach 速度/加速度使用同品质 Soldier Ant 的 2.5/0.75 倍。Ghost 默认防御避战、保持中立，Epic 以下不反击；Basic 数量按 Mecha Flower 规则。Starfish 无目标漂移，半血恢复状态持续到满血。Fire Burrow/Mound 无碰撞并使用无敌状态显示，火蚁释放加快。
- Mecha Wasp 真正加载/挂载导弹，左右挂载并发射，弹速四分之一；Hornet/Wasp 导弹免墙体碰撞。Mantis 按 Wiki 的十秒可叠加破甲进入统一负甲结算并保存快照，弹体使用原 Peas 单粒 SVG。Hel Beetle 传送使用红圈与五角星。
- 全部 37 种新增生物使用明确的原 SVG 部件、身体锚点、转轴与遮挡顺序；移除新增生物整图弹性动画。修复 Centipede/Leech 的错误 body 来源，Fly 分件、Roach 对齐、Silverfish 尺寸、Diver Ant 眼镜与后置翅膀、Mecha Crab 关节及激光。Digger/Ghost 复用表情计算，脸固定、瞳孔转向；Ghost 一次透明合成并以缓慢旋转锚点驱动轮廓。Cactus 原生刺扩大两倍且跨品质保持单刺尺寸。
- 左上 × 移到按钮组最右侧；护目镜位置上移并增加周边暗化。死亡画像继续冻结死前帧，包括新增程序花瓣的点数和动画时刻。

## 主要入口

- 服务端：`expansion_petals.cpp`、`expansion_mobs.cpp`、`expansion_controller.cpp`、`snapshot_service.cpp`。
- 客户端：`native_mob_rigs.js`、`native_mob_renderer.js`、`native_mob_face.js`、`native_ghost_renderer.js`、`procedural_petal_renderer.js`、`petal_asset_catalog.js`。
- 可视化：`web/tools/native_mob_preview.html`、`web/tools/native_petal_preview.html`。

## 协议与验证

版本 1.1.2。快照 format5 在原 presentation 后携带可选运行数值，槽位新增浮点计数和图案变体，避免 Sponge 大数值被 16 位上限截断。旧格式 0–4 仍可解析；差量比较、长度计算与恢复清理一并更新。

完整 CTest 四组 368 项通过；此后新增的 Ankh 与 Crown 随机落点测试包含在最终 Native 专项中，8 项通过（含本轮新增的 5 项玩法测试）。37 生物部件解码无错误；完整 game.js 手机横竖屏 20 项通过。576 组卡片数值对照、骰面/36 种骨牌组合、筹码配色/矩形镶边、浮点包对齐、双倍 Cactus 几何与死亡画像回归通过。

最终构建：`artifacts/native-rules-build-delivery.log`。完整回归：`artifacts/native-rules-ctest-final.log`。最终专项：`artifacts/native-rules-native-tests.log`。截图：`artifacts/native-mob-render/`。触屏客户端报告：`build/render-qa/menu-death-integration/report.json`。

浏览器验证使用隔离 Edge、静态素材与模拟网络，不是手机真机验收或全部动作与原版录像逐帧一致的证明。独立 FbtPlayAgent 未在本轮更新至 1.1.2，后续联机前需要同步其协议副本。

资料依据：用户本轮规则优先；螳螂破甲数值与持续时间参考 https://official-florrio.fandom.com/wiki/Mantis 。
