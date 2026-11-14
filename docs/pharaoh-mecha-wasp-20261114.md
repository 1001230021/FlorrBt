# 法老召唤物出土与机械胡蜂导弹寿命

备份：`D:/VSProject/FlorrBt-backups/before-pharaoh-mecha-wasp-20261114-105457.zip`。

- 法老召唤的绷带甲虫已有一秒 `CSummonEmergenceState`。问题在于旧版绷带甲虫的客户端分支直接画出本体，忽略潜地状态。现在潜地期间绘制黑色地下轮廓，一秒到期后再使用出土渐显效果。
- 机械胡蜂导弹的飞行寿命乘二，默认由五秒变为十秒；普通挂载发射、散射及挂载记录使用同一寿命计算。倍率随服务器 `missile_lifetime` 配置生效。

验证通过：

- Release 构建。
- 法老相关四项运行时回归，包括完整一秒潜地期间保持原地及到期出土。
- 机械胡蜂普通／散射导弹寿命回归，并确认普通胡蜂和地狱胡蜂保留原寿命。
- 实际游戏绘制入口验证：0 秒及 0.95 秒只显示地下黑色轮廓，1.05 秒后才显示绷带甲虫本体。

日志：`artifacts/pharaoh-mecha-wasp-build.log`、`artifacts/pharaoh-emergence-tests.log`、`artifacts/mecha-wasp-lifetime-tests.log`。

视觉验证：`artifacts/mob-animation-review/pharaoh-emergence.png` 与 `pharaoh-emergence-verification.json`。

未提交、推送、部署或重启现有服务。
