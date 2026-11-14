# 第一轮生物动画审查修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-leech-wasp-review-20261111-201939.zip`。本轮没有使用子代理，没有提交、推送、部署或重启服务。

- #04 沙漠蜈蚣潜地：依据权威 Burrow 动作或 digging 状态显示黑色潜地轮廓，身体各节同步；不再透出原有颜色。
- #14 水蛭：头和九节身体保留服务端碰撞及运动逻辑，客户端沿实际体节位置绘制连续、可拉伸的曲线。颜色和内外描边比例读取原 `leech.svg`，触角继续使用原路径。整条身体一次画外描边、一次画内描边，头部不重复盖圆环。
- 多只水蛭的归属由根实体 ID、64 位实体代数和完整体节序号决定；缺失体节时分段显示，不能按距离连到另一只水蛭，也不能把复用 ID 的新实体接到旧身体上。视野中只有身体时仍能绘制已收到的连续部分。
- #28 Mecha Wasp：原 SVG 只有一枚尾弹，拆出六条原生路径作为 `mecha_wasp_missile.svg`；原有两枚通用假挂弹改为一枚独立实体。
- #26 Hel Wasp：原 SVG 前部五枚三角导弹全部从本体移除，各自拆成独立 SVG 和实体；装填时保留原图五个挂点、大小、方向和遮挡关系，发射后只显示实际弹体。
- 两种专属导弹使用独立种类，保留机械制导、速度和地狱弹飞行逻辑；装填时不参与碰撞，发射后不再保留装饰假弹。热重载保存五个挂载槽及具体图案槽位，并撤销旧版机械双弹挂载。

`tools/extract_wasp_missiles.mjs` 直接从两份原 SVG 测量并生成导弹素材、客户端几何数据及 `src/Shared/wasp_missile_geometry.h`，没有另画导弹。服务端位置、碰撞半径和客户端渲染共用这份测量结果。

协议升级为 1.1.3：实体格式 6 增加可选体节归属，保留原格式 0–5 的读取和字段清理；字段大小计算、截断检查及差量比较已同步。运行时需要匹配版本的服务端与网页；独立 PlayAgent 不在本次修改范围，旧版本需要另行同步协议。

## 审查文件

- `artifacts/mob-animation-review/all-mob-animations-v1.1.3.gif`：完整 89 项，编号不变，1800×1300、12 FPS、288 帧、24 秒循环。
- 同目录 MP4：方便暂停及逐帧检查。
- `artifacts/leech-wasp-review/comparison.png`：两种胡蜂的原图、独立实体重组、发射示例，以及连续水蛭、黑色潜地示例。
- GIF 仍使用客户端实际绘制入口和模拟快照时间线，不是服务器实战录像。

## 验证入口

- `tools/test_leech_wasp_render.mjs`：体节归属、缺节、ID 复用、格式 6 对齐和截断、原生 SVG 重组像素对照、潜地颜色。
- `NativeWaspMountsMatchSvgAndSurviveLaunchAndRestore`：原生挂点/朝向/半径、实际发射、宿主清理、导弹运行时快照。
- `NativeLeechSnapshotsCarryRootGenerationAndActualSegmentOrder`：服务端九节身体的实际快照归属。
- `NativeSegmentIdentityRoundTripsAndChangesDelta`：64 位代数、差量检测、可选运行值、旧格式清理和截断。
- 构建和完整回归日志：`artifacts/leech-wasp-build-final.log`、`artifacts/leech-wasp-ctest.log`。

最终结果：Release 完整构建通过，CTest 四组共 373 项通过（21 + 217 + 6 + 129）；Native 专项 10/10，通过浏览器专项、渲染管线验证和 GIF 全帧解码验证。死亡淡出仍保留水蛭连续身体，不重新碎成圆形体节。
