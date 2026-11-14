# 第二轮生物动画审查修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-animation-review-round2-20261111-204459.zip`。本轮未使用子代理。

| 编号 | 修正 |
| --- | --- |
| #01 Cactus | 原生单刺长度和宽度均比上一轮缩小 15%，保持跨品质固定单刺尺寸。 |
| #15 Fly | 原 SVG 路径 2、3 的翅膀绘制在路径 0、1 的身体上方。 |
| #21 Moth | 按原图顺序绘制身体、触角、翅膀，保留原图半透明翅膀。 |
| #22 Hel Beetle | 传送不再改变本体透明度，保留原有传送阵。 |
| #23 Wasp | 移除本体内置尾弹，将原 SVG 路径 0、1 拆为 `wasp_missile.svg`，接入与 Hornet 同类的独立装填、发射和重载流程。服务端挂点、尺寸、朝向和客户端图像共用提取结果。 |
| #25 Hel Centipede | 主 SVG 共 9 条路径，仅有一个独立身体样式及一组头部路径；未凭空添加随机变种。另一个命名为 `hel_centipede_body.svg` 的历史下载实际来自 `/petals/60.svg`，不能当作额外生物体节使用。 |
| #36 Diver Ant | 拆开腹部和头部前景，恢复原图“腹部 0–1 → 翅膀 2–3 → 头部及潜水镜 4–17”的顺序。 |
| #37 Ghost | 加强局部径向和切向布朗运动，缓慢整体锚点转动保持原样；扩大离屏边距以免轮廓裁切，身体和表情仍只透明合成一次。眼框与瞳孔一起服从攻击表情裁剪，消除完整椭圆穿出斜边的瑕疵。 |
| #38 Summoned Mummy | 使用原 Bandage Beetle 的绿色身体和绷带配色，不再走黄色召唤甲虫换色。 |
| Leech | 先绘制原 SVG 口器，再绘制连续身体；口器根部正确被身体遮挡，不再压在身体上。 |

动画审查导出同时修正了弹体顺序：导弹在宿主身体之前绘制，与真实客户端 underlay 顺序一致。花瓣仍绘制在原有层级。

## 验证和审查材料

- `tools/test_native_mob_render.mjs --round2`：在隔离 Edge 中将 Moth、Fly、Diver Ant 的实际分件渲染与原图做像素对照；检查 Mummy 原配色、Ghost 连续变形及单次透明度、传送前后透明度和导弹层级。
- `tools/test_leech_wasp_render.mjs`：三种 Wasp 原生挂弹重组、水蛭口器和身体的实际绘制顺序，以及既有连接归属和协议检查。
- `NativeWaspMountsMatchSvgAndSurviveLaunchAndRestore`：覆盖普通、机械、地狱三种胡蜂的真实装填、发射和快照恢复。
- 全部生物的更新动画：`artifacts/mob-animation-review/all-mob-animations-review-2.gif`，同目录 MP4 可暂停逐帧看，原编号保持不变。
- 专项对照图：`artifacts/native-mob-render/review-round2.png` 和 `artifacts/leech-wasp-review/comparison.png`。

协议仍为 1.1.3；本轮不新增网络字段。没有提交、推送、部署或重启正在运行的服务。

最终验证：Release 完整构建通过；CTest 四组共 373 项通过（21 + 217 + 6 + 129）。Moth／Fly／Diver Ant 原图对照像素 RMSE 为 2.54／2.11／1.22；Ghost 三态中心透明度均为 158/255，传送前后 Hel Beetle 中心像素一致。导出时间线仅提高普通 Wasp 的展示飞行速度，方便检查弹体离开宿主，未修改服务端弹速。
