# 图鉴数值与统一普通攻击

修改前备份：`D:/VSProject/FlorrBt-backups/before-codex-attack-fixes-20261113-222303.zip`。

## 攻击入口

- 玩家控制器提交瞄准方向给 `IAttackableMob::TryAttackInDirection()`，不再要求玩家携带 AI 目标。
- Hornet、Wasp、Mecha Wasp、Hel Wasp、Scorpion、Mantis、Shell 的普通攻击共用生物自身的装填、前摇、发射和冷却流程。AI 通过 `TryAttack(target)` 提交请求。
- Hornet 的无目标主技能也保存明确方向，避免前摇转身后按新朝向反向发射。技能与普通攻击共用装填和冷却，不能同时重复发射。
- Mecha Crab 的激光必须由攻击请求驱动，玩家松开攻击后停止伤害。切换世界或恢复快照时清除尚未消费的单帧请求。束长、墙体阻挡及电伤计算沿用原规则。
- 水母放电的执行和冷却移至生物，AI 保留周期放电；玩家控制后按攻击放电，可攻击敌对生物。控制器只保留旧快照冷却的兼容读取。
- 高阶普通／魔法萤火虫的主动放电接入普通攻击；玩家接管后由攻击输入触发，受击反击仍为被动能力。换控制器不会重置生物持有的冷却。
- Crab 明确将冲刺作为普通攻击，不在技能基类中隐式把所有生物的第零技能当作普通攻击。

## 生物图鉴

- 展示服务端生物原型的基础生命、碰撞伤害、护甲、体型半径、质量、视野、速度、加速度和转向速度；按需显示拾取范围、被侦测倍率、额外命中次数和身体节数。体型半径不表示幽灵、巢穴等一定参与物理碰撞。
- 数据直接来自 `CMobPrototype::BuildStats()`，不创建查询用实体，不调用生成回调，不消耗随机数，也不会重复应用质量倍率。
- 仙人掌、灌木、海绵的随机体型采用与生成流程共用的 `MobSpawnSize()` 规则。仙人掌和灌木额外展示生命范围，海绵不随体型改变生命。
- 明确标注基础模板数值不包含装备、状态及 AI 移动修正；投射物和技能伤害另算。
- 新查询包为 `0xf6`，响应为 `MobInfo (0x22)`。只允许认证玩家读取已解锁图鉴；Expensive（扩展）击杀不计入图鉴，不与 Common 合并，也不能解锁 Common 的查询。
- 服务端按会话限流；客户端延迟 80ms 查询，缓存最多 96 档、有效期 30 秒，超时重试一次。响应必须匹配请求编号、生物和品质，连接重建会清空缓存。
- 数值更新不重建掉落卡；浮窗随内容高度重新定位。手机触摸离开不再触发鼠标悬停式自动关闭，点击外部和滚动仍会关闭。

## 使用与验证

协议版本已同步到 **1.1.4**，新版服务端和 Web 客户端须一起使用。未重启现有服务，未提交、推送或部署；没有使用子代理。

验证结果：Release 构建通过，完整 CTest 四组共 **389 项**测试通过（账号 21、运行时 232、传输 6、共享规则与协议 130）。下面列出的客户端和实际浏览器检查也全部通过。

- Release 构建日志：`artifacts/codex-attack-mob-info-build.log`。
- 完整 CTest 记录：`artifacts/codex-attack-mob-info-ctest.log`。
- `tools/test_mob_info.mjs`：协议、请求合并、超时重试、迟到响应、缓存失效和翻译数值行。
- `tools/test_codex_ui.mjs`：原有图鉴、手机虚拟行和掉落卡复用回归。
- `tools/test_mob_info_browser.mjs`：在实际 Edge 中检查桌面、手机、小屏和横屏图鉴详情；截图位于 `artifacts/mob-info-review/`。截图采用隔离资料回复，不连接正式服务。
- `tools/test_native_mob_render.mjs`、`tools/test_expansion_client.mjs`、`tools/test_native_values.mjs`、`tools/test_render_pipeline.mjs` 和 `tools/test_weather_protocol.mjs` 验证原生渲染、扩展素材及既有协议布局。
