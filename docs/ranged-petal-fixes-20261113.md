# 远程生物、花瓣行为与原生贴图修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-ranged-petal-fixes-20261113-172659.zip`。本轮未使用子代理，未提交、推送、部署或重启现有服务。

## 生物和弹体

- 普通 Wasp、Mecha Wasp、Mantis、Scorpion 先转向再发射；普通胡蜂用尾部朝向目标，机械胡蜂面向目标方向的左后或右后方（±135°），导弹仍朝目标发射。普通 Hornet 也在前摇内转身，发射后保留原有后坐力。
- Wasp、Mecha Wasp、Hel Wasp、Mantis 使用实际速度后坐力和恢复窗口，不会被后续运动阶段立刻清零。Scorpion 不产生后坐力。
- Hel Wasp 保留当前朝向发射，每枚弹体独立在 360° 内随机选择方向；装填 0.5 秒、前摇 0.15 秒。普通、机械胡蜂沿用 Hornet 的装填与前摇配置。
- Mecha Wasp 的弹体继续使用本体 SVG 拆出的六条原生路径，独立加载，不使用花瓣导弹图代替。
- Scorpion 从本体 SVG 的路径 22、23 拆出 `scorpion_missile.svg`，按原图坐标、轮廓与描边建立独立装填实体。本体移除重复针刺；装填态的针刺位于尾部上层，射出后进入弹体层。低于 Legendary 仍只射一次，Legendary 起保留五秒装填。
- 远程生物移除切向绕圈逻辑，统一接近、制动及后退。Hornet 同步使用这套保持距离规则，Mecha Crab 的后退速度倍率为 1.8，其余为 1.5；状态减速及移动目标限制仍生效。
- Pharaoh Beetle、Hel Beetle 的质量、半径、移动速度、加速度及转向速度取同品质 Beetle。三种胡蜂、Scorpion、Mantis 的质量和半径取同品质 Hornet。参考原型取全局质量倍率前的属性，避免重复叠乘。
- Summoned Sandstorm 复用普通 Sandstorm 绘制函数，图像、三层透明度、旋转速度一致；半径取甲虫召唤体型曲线的两倍，保持有界增长。

## 花瓣

- Ankh 的长时间装填改回 preload，reload 为 0.5 秒。加载后正常环绕，首次攻击才固定锚点；只有破坏或卸装触发回程，切换攻击模式本身不会传送。未固定时破坏使用当前花瓣位置，固定后使用锚点；宿主清理和跨世界边界仍受原有约束。
- Laser 不再接受攻击模式 reach 和额外 reach 延长，防御距离与独立束长规则保留。
- 修复新增花瓣裁剪后再次归一化放大的问题，原生与程序花瓣共用 SVG 110 单位画布和世界贴图尺寸换算。裁剪只移除留白，不改变原图在世界中的尺寸比例。
- 重新测量本地 141 份素材，边界包含父级变换与描边。Sand 的旧裁剪坐标未计入平移，现已更新，原六边形完整显示。
- Dice、Domino、Chip 直接程序绘制从原 SVG 提取的路径与变换。Dice／Domino 的外壳、填充、边框、倾角和 Domino 分隔线保持原图，只替换点数；Chip 保留原生轮廓、矩形镶边和内圈虚线，沿用品质配色。移除旧手绘壳体代码。
- 死亡画像保留同一帧数值和贴图比例，避免程序花瓣在画像中被重复放大。客户端 Ankh 资料同步新的 preload／reload。

## 验证

- Release 完整构建通过，CTest 四组共 **376 项**通过（21 + 220 + 6 + 129）。新增覆盖实际后坐位移、蝎子无后坐、机械胡蜂朝向、参考体型质量、无切向绕圈、Ankh 的环绕及装填、Laser reach。
- `tools/test_native_petal_fidelity.mjs`：Dice／Domino／Chip 外壳路径与原 SVG 一致，全部点数面的外壳透明遮罩不变；Sand 原图重组像素差为 0，召唤与普通沙尘暴同条件绘制差为 0。
- `tools/test_leech_wasp_render.mjs`：普通／机械／地狱胡蜂及蝎子的独立弹体与原图重组对照通过。
- 花瓣卡片 576 组属性对照、浮点协议、扩展客户端、死亡装备、触屏控制及渲染管线验证通过。
- 原编号不变的完整审查动画：`artifacts/mob-animation-review/all-mob-animations-review-3.gif` / `.mp4`。花瓣对照图：`artifacts/native-petal-fidelity/comparison.png`。

构建与回归日志：`artifacts/ranged-petal-build-final-20261113.log`、`artifacts/ranged-petal-ctest-20261113.log`。协议仍为 1.1.3，本轮未新增网络字段。

后续配色微调：按用户要求，召唤沙尘暴单独改为略偏黄的三层沙色；普通沙尘暴不换色，透明度和旋转继续共用同一组参数。浏览器像素验证透明度最大差值为 0。最新配色见 `artifacts/native-petal-fidelity/comparison.png`，第三轮 GIF 保留调色前的审查画面。
