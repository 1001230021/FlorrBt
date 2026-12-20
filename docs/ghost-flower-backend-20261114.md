# Ghost 后端改为真正的 Flower

上轮只修改了客户端外观，后端仍是 `CExpansionMob : CMultiSegmentHeadMob<SMobStats>`，Basic 由 `CExpansionMissile::GhostPetal` 模拟。该路径没有真正的花瓣槽，也没有共用 Flower 的耐久、装填、攻防轨道及 NPC 配装流程。

修改前备份：`D:/VSProject/FlorrBt-backups/before-ghost-flower-backend-20261113-233846.zip`。

## 当前关系

```mermaid
classDiagram
    CFlower <|-- CGhostFlower
    CAttackableMob~SFlowerStats~ <|-- CFlower
    CMob~SFlowerStats~ <|-- CAttackableMob~SFlowerStats~
    CMobBase <|-- CMob~SFlowerStats~
    CEntity <|-- CMobBase
    CGameWorld "1" *-- "多" CEntity : unique_ptr 所有权
    CEntity --> CGameWorld : 借用
    CEntity <|-- CProjectile
    CProjectile <|-- CPetal
    CFlower "1" *-- "多" CPetalSlot : vector
    CPetalSlot --> CPetal : 非拥有索引
    CPetal --> CGhostFlower : owner 弱句柄
    CMobBase "1" *-- "0..2" IController : 当前与挂起 unique_ptr
    IController <|-- CMeleeController
    CMeleeController <|-- CNeutralMeleeController
    CNeutralMeleeController <|-- CGhostController
```

- 实体为独立的 `CGhostFlower final : public CFlower`，属性类型为 `SFlowerStats`，不再属于通用扩展生物或多节生物。
- Basic 使用标准 `CPetal` 与 `CBasicBehavior`。槽位数继续与机械花相同，随品质增加并最多十五槽。
- 花瓣的耐久、装填、状态抑制、轨道、归属清理、控制配装及世界迁移使用现有 Flower 流程。迁移后按标准规则清理旧花瓣，并在目标世界重新装填。
- 世界拥有实体；花朵拥有槽位，槽位只索引实体，花瓣以带世界身份和代数的弱句柄指向花朵。

## Ghost 专有部分

- `CGhostController` 单独维护中立避让和受击反击。避让对象与反击目标使用不同的弱句柄，不因发现附近对象就进入攻击模式。
- Epic 以下受击仍防御逃离；Epic 及以上可反击。Expensive 沿用技能资格规则。
- 花朵身体不参与实体推挤；对墙体的处理沿用此前生物半径。
- 可见性统一检查 Ghost 及其真实花瓣和投射物的归属，未具备观察条件的玩家不会只看到一圈花瓣。
- 通用伤害来源策略由 `CEntity::CanDealDamageTo()` 提供，Ghost 实现自身规则；投射物沿归属链继承限制，基础实体及碰撞代码不直接依赖 Ghost 类型。
- 攻、防、普通表现来自真正的 Flower 状态；同一模式下更新瞄准角度不会重新启动动作序列。

## 旧存档

- Ghost 的运行时快照版本为 2，Flower 的槽位及装填状态使用原有快照格式。
- 仅明确识别出的旧版 Ghost 扩展快照可以缺少 Flower 数据，避免把新版损坏记录误当作旧数据。
- 旧 `controller.expansion` 在 Ghost 上映射为 `controller.ghost`，包括玩家控制时挂起的 AI。
- 旧 `GhostPetal` 转为真实 Basic，保留实体 ID、代数、位置和剩余耐久比例，随后使用正常花瓣生命周期。
- 旧版玩家控制 Ghost 的临时背包会补入真实 Basic 槽位，保留原有临时背包物品及正式账号身份。
- 旧投射物花瓣的生成、独立轨道及独立补充逻辑已移除。旧枚举仅供存档转换和旧协议兼容。

## 验证记录

更新后的 Visual Studio 完成 Release 干净构建；完整 CTest 四组共 **395 项**测试通过（账号 21、运行时 238、传输 6、共享规则与协议 130）。Ghost 专项 8/8 通过。89 项正常／Dev 动画预览保持逐像素一致。

- Ghost 专项记录：`artifacts/ghost-flower-backend-focused.log`。
- 干净构建记录：`artifacts/ghost-flower-backend-clean-build.log`。
- 完整回归记录：`artifacts/ghost-flower-backend-ctest.log`。
- 动画预览工具也改用真实 Basic 的协议类型。
- 合并动画更新为 `artifacts/mob-animation-review/all-mob-animations-review-7.gif`，同目录提供 `.mp4`。

未提交、推送、部署或重启现有服务，协议仍为 1.1.4。本轮没有使用子代理。
