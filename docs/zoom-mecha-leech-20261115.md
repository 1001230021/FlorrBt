# 视野缩放、机械花和水蛭修正

## 视野

- 游戏滚轮、快捷键、控制台与双指缩放共用目标值和显示值。显示按时间指数缓动，速率 12/s，约 250ms 完成 95% 的变化；连续输入和反向输入都从当前显示值接续。
- 最近端固定为 **768 世界单位（3 tile 半径）**，沿用默认玩家 3072 视野原来的 25% 最近端。触角、控制其他生物或增加视野不会再把最近端拉远。
- 25～100 表示从最近端到权威视野的缩放行程；默认玩家的比例与原来一致。权威视野本身小于 768 时，显示范围以该权威视野为限，不扩展网络提供的信息。
- 双指手势按世界半径累计小幅变化，避免每次变化不足 1% 时被取整吞掉。
- Dev 滚轮也使用相同缓动，持续保持鼠标下的世界坐标；拖动、换世界及关闭面板会取消旧缩放目标。
- 只改变显示相机，没有新增实体预测或延迟补偿。

实现：`web/src/view_zoom.js`、`camera.js`、`render_timing.js`、`game.js`、`dev_debug_ui.js`。

## 机械花

- 从 `web/assets/mecha_flower.svg` 读取原始主体路径，解析一次后缓存 Path2D。
- 后部多边形与前部多边形（填充及描边）围绕 SVG 的 `(55,55)` 中心，以 **6 rad/s** 同速反向旋转。保留原路径和 3.5 单位描边，主体外沿对齐实体半径。
- 不把原卡片周围的五枚静态齿轮画入身体；游戏已有真正的 Cogwheel 花瓣实体负责其轨道和装填。
- 身体旋转独立于 Flower 表情；普通、攻击、防御、死亡继续共用现有五官。灰色身体与眉部补色使用同一调色板，状态变色也保持一致。
- 删除旧整图绘制、颜色滤镜和手绘机械花回退路径；素材未就绪时短暂使用共享花朵灰色身体。

实现：`web/src/mecha_flower_renderer.js`、`flower_renderer.js`、`game.js`。

## 水蛭

- 水蛭原型的体节最大相对角度从 0.8 改为 π，即允许任意方向弯折。
- 仍保留体节归属、链顺序、间距和共享生命约束；蜈蚣仍保持原有 0.8 弧度限制。
- 新增运行时回归用例覆盖正负多个角度、连接间距、有限坐标和蜈蚣限制。

实现：`src/Server/Game/entities/expansion_mobs.cpp`。

## 验证与备份

- Release 构建：`artifacts/zoom-mecha-leech-build.log`。
- 水蛭专项：4/4，`artifacts/zoom-mecha-leech-tests.log`。
- 全套 CTest：4/4 组、398/398 用例通过，`artifacts/zoom-mecha-leech-ctest.log`。
- `tools/test_zoom_mecha_browser.mjs`：真实滚轮、连续双指输入、三种视野端点、缓动反转、原生路径同速反转、五官不转动、攻击遮罩无黄色。
- `tools/test_render_pipeline.mjs`、`test_render_workload.mjs`、`test_dev_debug.mjs`、`test_mobile_ui.mjs`、`test_ghost_flower_petal_scale.mjs`、`test_native_mob_render.mjs` 通过。
- 普通与 Dev 绘制对比覆盖 89 项；动画导出器显式等待机械花主体路径就绪。
- 机械花专项预览和数值证据：`artifacts/zoom-mecha-leech-review/`。
- 全部 89 项生物动画更新至 `artifacts/mob-animation-review/all-mob-animations-review-20261115.gif` 及同名 MP4。
- 修改前备份：`D:\VSProject\FlorrBt-backups\before-zoom-mecha-leech-20261115-000450.zip`。

未提交、推送、打包部署或重启运行中的游戏服务。
