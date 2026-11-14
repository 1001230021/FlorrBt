# 幼虫毒伤、Ghost 轮廓与控制视角修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-larva-ghost-fixes-20261113-202640.zip`。没有使用子代理，也未提交、推送、部署或重启现有服务。

## 幼虫毒伤

Firefly Larva 抓取施毒的基础 DPS 取“原毒伤配置经品质缩放的结果”与“当前碰撞伤害 ×26”中的较大值。这样在正常数值范围内严格大于碰撞伤害 ×25，并能跟随品质和运行时增伤变化；Common 默认碰撞伤害 5 时，最低毒 DPS 为 130。毒状态刷新周期、剩余寿命和结算路径保持原样。

## Ghost 轮廓

用户确认“偏中间”指轮廓顶点更常位于各自摆动范围的中部，未增加向地图中央移动的 AI 策略。

- 所有顶点以相同的 `0.065 rad/s` 慢速公转，约 96.7 秒一圈。
- 取消切向随机偏移，局部变化只影响半径，因此不会让各顶点的实际角速度忽快忽慢。
- 各顶点使用不同的时间相位，边的两个端点不再同时切换变形阶段。
- 多个独立噪声样本取平均，让位置分布更集中在局部中段。保留连续、有限幅度的轮廓变形；测试采样中约 63% 的位置位于中段附近。
- 边数仍随体型有限增长，脸不跟随外轮廓旋转，整体依旧只透明混合一次。

## 可见性与控制

- Ghost 视角具有原生识别能力，可看见其他 Ghost 和 Ghost 花瓣。
- 任意生效的 Paranormal Goggles 都能显示各品质 Ghost；显示与伤害品质分离，护目镜的伤害／交互仍沿用原有品质条件。
- 控制 Ghost 时，攻击、防御、普通状态同步到表现快照；重复输入不会重复重置同一动作。
- 已有环绕花瓣在控制导致阵营变化后同步宿主阵营，避免继续使用旧阵营。
- 普通视角没有护目镜时，仍不发送 Ghost 及其隐藏花瓣；其他普通视觉过滤不变。

## 验证入口

- `NativeFireflyLarvaPoisonExceedsTwentyFiveTimesCurrentContactDamage`：多品质及运行时四倍增伤后检查实际毒状态 DPS。
- `NativeControlledGhostSeesGhostsAndKeepsAttackPresentationAndPetalTeam`：原生识别、控制表情及阵营同步。
- `GhostSnapshotsRequireGogglesAndDoNotLeakTheirProjectiles`：实际玩家快照、低品质护目镜显示高品质 Ghost、接管后的视角及花瓣可见性。
- `tools/test_ghost_geometry.mjs`：精确相同角速度、连续性、有界变形、中心偏好和回放确定性。
- 原生视觉和 Dev／普通渲染一致性检查通过；动画保持旧编号，更新文件为 `artifacts/mob-animation-review/all-mob-animations-review-5.gif` / `.mp4`。

构建及测试日志：`artifacts/larva-ghost-build-20261113.log`、`artifacts/larva-ghost-native-20261113.log`、`artifacts/ghost-control-snapshot-20261113.log`、`artifacts/larva-ghost-ctest-20261113.log`。

最终结果：Release 构建通过，CTest 四组共 383 项通过（21 + 227 + 6 + 129）；Native 专项 20/20，Ghost 玩家快照专项 1/1，通过轮廓数学与浏览器视觉验证、89 项同状态渲染一致性及 288 帧 GIF 解码验证。
