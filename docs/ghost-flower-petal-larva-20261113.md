# Ghost Flower 模板、旧花瓣尺寸与萤火虫幼虫

修改前备份：`D:/VSProject/FlorrBt-backups/before-ghost-petal-larva-20261113-231943.zip`。

## Ghost

Ghost 直接使用 `drawFlowerDisc()` 和 `drawFlowerFace()`，共用 Flower 的五官比例、瞳孔追踪、攻击眉形、嘴形和死亡表情。原来提取 Ghost SVG 五官的路径已经移除，Ghost 绘制也不再等待 SVG 解码。

身体使用灰色调色板，轮廓沿用已有的有限增长边数、所有顶点同速慢转、错峰且偏向局部中间的布朗运动。身体、眼睛和嘴先不透明绘制到复用的离屏画布，再以 0.62 透明度整体合成，避免眼睛和攻击遮罩在半透明身体上重复叠色。

## 花瓣

旧花瓣的场景贴图统一乘以 1.5，沿用当前新花瓣的视觉大小偏好。倍率单独放在 `petal_geometry.js`，用于旧花瓣正常绘制、原有导弹绘制及死亡画像末帧尺寸采样。Ghost 携带的 Basic 也使用同一尺寸规则。原有 Wax、木板和致幻蘑菇等特殊视觉比例继续叠乘。

新花瓣保留当前原生 SVG、程序贴图的尺寸和动画。卡片布局、碰撞半径、轨道距离及伤害判定不随场景贴图倍率改变。

实际游戏绘制入口的像素测量，在相同世界半径下，Basic／Rose 宽度由 22 增至 32 像素、Leaf 由 23 增至 34 像素、Missile 由 26 增至 39 像素；整数边界和抗锯齿会让像素宽度比略有舍入。

## 萤火虫幼虫

基础生命及全部伤害翻倍，稀有度倍率沿用原规则，头部与身体节数、共享生命机制保持原样。

| Common 项目 | 修改前 | 修改后 |
|---|---:|---:|
| 基础生命 | 200 | 400 |
| 碰撞伤害 | 5 | 10 |
| 头部／普通体节电伤 | 13 | 26 |
| 尾部电伤 | 25 | 50 |
| 配置毒伤／秒 | 50 | 100 |
| 实际毒伤保底／秒 | 130 | 260 |

毒伤保底继续取当前碰撞伤害的 26 倍，所以实际毒伤仍严格超过碰撞伤害的 25 倍。

## 审查资料

Release 构建通过，完整 CTest 四组共 **390 项**测试通过（账号 21、运行时 233、传输 6、共享规则与协议 130）。新增回归验证幼虫头部和所有体节的生命、碰撞、毒伤和电伤。

四种 Ghost 表情与 Flower 模板的五官区域像素误差均为零，最大透明度均为 158/255。89 项表现的正常场景和 Dev 绘制逐像素一致；原生花瓣外形、Ghost 轮廓连续性和死亡画像相关回归也通过。

- `artifacts/ghost-flower-petal-review/comparison.png`：Flower 与 Ghost 四种表情，以及旧花瓣调整前后的对比。
- `artifacts/ghost-flower-petal-review/verification.json`：表情像素误差、透明度和花瓣尺寸测量。
- `artifacts/mob-animation-review/all-mob-animations-review-6.gif`：89 项生物／体节表现的合并动画，两个页面，共 288 帧。
- 同目录 `.mp4` 提供视频版本。
- Release 构建记录：`artifacts/ghost-petal-larva-build.log`。
- 完整回归记录：`artifacts/ghost-petal-larva-ctest.log`。

本轮未使用子代理，未提交、推送、部署或重启现有服务。协议仍为 1.1.4。
