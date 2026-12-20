# Controller 目录整理与接续摘要

## 当前结果

- 非 Open 的 `IGameController` 玩法放在 `src/Server/Game/controllers/<name>/`：`waiting`、`mutable_terrain`、`pvp`、`ant_kingdom`、`deathmatch`、`sandbox`、`mob_pvp`、`termite_mound`。
- 共迁移 27 个服务端文件。`ant_kingdom` 包含 `eou_team`、`eou_slot_proxy`、`entities/eou_mob`；共用 `match_rules` 在 `controllers/shared/`；统一工厂在 `controllers/world_controller_factory.h/.cpp`。
- 默认 `opencontroller`、`open_*`、`spawn_rules` 留在 `Game/gamecontrollers/`。实体 AI 的 `IController` 文件保持原位，与世界玩法接口区分。
- 服务端格式、命名、位置、常用方法、生命周期、参数校验、注册和快照接口见 [服务端规范](../src/Server/Game/controllers/README.md)。
- 客户端通用房间配置 JS/CSS 移至 `web/src/controllers/shared/`，等待房装配入口和样式在 `waiting/`。美术/音频专属资源目录约定为 `web/assets/controllers/<name>/`。没有专属素材的模式复用公共渲染，不创建重复或空素材目录。
- 客户端格式、命名、入口、依赖注入、特征权限、消息/断线清理和资源流程见 [客户端规范](../web/src/controllers/README.md)。
- 更新所有 C++ include、ES module/CSS import、HTML、Visual Studio 项目/过滤器及相关工具/测试路径；根 README 与 web README 均链接规范。
- 本轮不改变玩法规则、快照键或协议，仍为 1.2.2；没有提交、推送或部署。

## 验证

- CMake Debug 服务端、运行时测试目标构建通过。
- `test_controller_layout.mjs` 检查目录归属、命名、C++/JS/CSS 引用及 MSBuild 项目项。
- `test_boundary_contracts.mjs`、`test_extensions_architecture.mjs`、房间配置 client/feature/protocol 测试通过。
- 隔离浏览器的 `test_room_config_ui.mjs` 与完整客户端 `test_panel_lifecycle.mjs` 通过。
- 运行时专项通过：`RoomConfig`、`ControllerFactoryKeys`、`EouBoardBorrow`、地形控制器切换历史、Deathmatch 阵营恢复、Sandbox 快照、白蚁巢子世界及热重载。
- Visual Studio 原生 `FlorrBt.Server.vcxproj` Debug 构建通过，生成 `x64/Debug/FlorrBt.Server.exe`；MySQL/OpenSSL 运行库复制完成。

## 接续注意

- 工作区包含大量前面任务的未提交修改，不可整体回滚；目录迁移表现为旧路径删除、新路径新增，Git 尚未暂存。
- 上一轮槽位图标已修为只显示 `residualX/Y + residualVx/Vy * dt`，正常轨道不应再叠到卡槽平移。重载遮罩 `z-index:3`，卡片栈为 2；本轮保留该修复。
- 用户偏好简短反馈和较低推理开销；系统上下文压缩不能由当前工具直接触发，本文件可用于精简接续。
