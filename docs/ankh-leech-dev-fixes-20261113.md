# Ankh、弹道、水蛭与 Dev 视觉一致性修正

修改前备份：`D:/VSProject/FlorrBt-backups/before-ankh-leech-dev-fixes-20261113-192950.zip`。未使用子代理，没有提交、推送、部署或重启现有服务。

## 本轮修改

- Ankh 固定后保留槽位引用，停止自动补发；销毁或卸装后才回程并进入原有 reload。槽位复制天赋不能给单槽增加 Ankh 副本。旧快照中的脱槽锚点重新占位；同槽重复旧实例按 Transformed 撤销，不触发额外传送。
- Hel Wasp 改为直线弹道，每枚导弹仅在当前面向的 ±2.5° 内随机偏转。取消 Hel 弹体的正弦横向运动，保留 0.5 秒装填。
- 实际远程发射后坐速度统一为上一轮的 1/4，覆盖 Hornet 和扩展远程发射路径；Mantis 的附加视觉后坐同步减小。Scorpion 仍无后坐。
- Summoned Sandstorm 继续共用普通沙尘暴的透明度、三层结构和转速，配色进一步调黄；颜色采用 `#ead36e`、`#d2bc60`、`#bba651`。像素验证透明度差为 0。
- Leech 的根和体节半径均缩为原来的 25%，约束间距随半径同步缩小。只有头部显示血条和名称。
- Leech 原生口器朝向并非 -135°，旧统一朝向造成了偏斜。现在按原 SVG 口器方向校准，并沿头部与首体节的切线朝前。口器直接绘制原始 SVG Path2D 和描边，避免位图上采样模糊，身体仍为连续双层曲线。
- Digger 的碰撞半径按身体圆盘外缘 `30.917/40.834` 缩放，渲染锚点同步调整以保留原有整图大小。锯齿不参与碰撞半径，独立以 2.2 rad/s 持续旋转，脸盘固定。

## Dev 与普通界面差异的原因和处理

1. Dev JSON 漏发 presentation、runtimeValue、segment，以及槽位运行态，导致导弹种类、随机花瓣图案、计数、激光长度及连续体节丢失。观察快照现在复用快照层完整的视觉投影，包含独立 renderRadius，检查器保留真实物理 radius。
2. Dev 把实体 ID 换成负数，改变了按 ID 生成的瓢虫斑点、轮廓和初始相位。现在保留真实 ID，并将动画缓存按场景隔离；64 位代数统一转换为协议使用的十六进制键。
3. Dev 固定使用设备像素比，普通游戏使用渲染设置和自适应像素比，两边清晰度策略不同。现在共用当前渲染比例；动作强度也复用同一位置采样与步态函数。
4. 精灵缓存仅依据局部绘图尺寸和 DPR，没有计入 Canvas 的完整缩放矩阵。原生部件经过坐标缩放后会放大小尺寸缓存。现在按实际设备像素尺寸分桶，队列保存当时的缩放参数；Ghost 离屏画布也参考实际绘制像素比。

## 验证

- Release 构建通过。完整 CTest 四组 380 项通过（21 + 224 + 6 + 129）。随后补充旧 Ankh 快照兼容处理，最终 Native 专项 18/18 通过。
- 原生服务端测试覆盖槽位长期占用、破坏后重载、旧锚点重新占位及无传送去重、窄角直线弹道、后坐倍率、体型和完整观察者快照（包括 Sponge 浮点计数与 Monstera 显示半径）。
- 相同状态下 89 项 Dev／普通绘制像素一致；旋转缩放缓存、分辨率设置、Dev 工作台、移动快照、死亡装备、触屏与原生花瓣对照通过。
- 几何专项验证 Digger 静止、攻击、防御转速一致，内圈脸盘像素不变而外齿转动；口器为原生矢量、朝前；血条像素计数头部 1106、体节 0。

审查：`artifacts/mob-animation-review/all-mob-animations-review-4.gif` / `.mp4`，原编号不变。碰撞圈和口器放大图：`artifacts/mob-animation-review/geometry-review.png`。

日志：`artifacts/ankh-leech-dev-build-delivery-20261113.log`、`artifacts/ankh-leech-dev-native-delivery-20261113.log`、`artifacts/ankh-leech-dev-ctest-final-20261113.log`、`artifacts/dev-gameplay-consistency-20261113.log`。
