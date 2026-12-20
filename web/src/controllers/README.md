# 附属玩法的客户端目录规范

修改附属玩法时，把该玩法的 JS、CSS 和界面模块放在 `web/src/controllers/<controller_name>/`；美术、音频放在对应的 `web/assets/controllers/<controller_name>/`。目录名与服务端一致，使用 `snake_case`；世界玩法同时对应 `world_controller.<controller_name>` 的后缀，实体 AI controller 使用自身的注册键。

| 目录名 | 对应玩法 |
| --- | --- |
| `waiting` | 等待房和开局前的玩法配置入口 |
| `mutable_terrain` | 可变地形 |
| `pvp` | PvP |
| `ant_kingdom` | 蚁国 / EOU；不另建 `eou` 别名目录 |
| `deathmatch` | 死斗 |
| `sandbox` | 沙盒 |
| `mob_pvp` | 生物乱斗 |
| `termite_mound` | 白蚁丘专属控制逻辑的配套表现 |
| `shared` | 被多个玩法复用的配置 UI、协议适配和资源 |

没有专属客户端资源的玩法沿用公共实体渲染，不必创建空目录。Open 主玩法的现有客户端代码保留公共入口；新增附属玩法不要继续堆进 `game.js`、`styles.css` 或通用贴图目录。

## 当前文件

```text
web/src/controllers/
  waiting/
    room_config_feature.js    # installWaitingRoomConfig：装配入口、消息、断线清理
    room_config_feature.css   # 等待房快捷按钮，并导入共用配置面板样式
  shared/
    room_config_client.js     # 权威 schema/state/result、请求、pending 和超时
    room_config_ui.js         # 通用表单、集合编辑、草稿和只读显示
    room_config_map_picker.js # 地图缩略图和坐标选择
    room_config.css           # 配置面板、选点弹层和移动端样式
```

房间配置字段由所选服务端 controller 的 schema 提供，因此表单和网络适配归 `shared`；只有等待房提供的特征入口归 `waiting`。不要为每种玩法复制同一份配置面板。

## 格式、命名与接入

- 文件和目录使用 `snake_case`，例如 `mob_pvp/scoreboard.js`、`mob_pvp/scoreboard.css`；函数使用 `camelCase`，工厂用 `createXxx`，一次性装配入口用 `installXxx`。
- 导出具名函数，依赖通过参数传入；构造阶段不要主动打开窗口、连接新 socket 或读取账号。`game.js` 只保留安装调用与共享依赖的注入。
- 专属入口统一使用 `registerClientFeature(key, registration)`，可见性和访问权以服务端特征清单为准。通过 `invokeClientFeature()` 打开，不凭地图名或 schema 是否到达推断权限。
- 窗口使用公共 `UiPanel` / `UiPanelManager`，提供 `show()`、`hide()`、`isOpen()` 等入口；打开时通过注入回调释放游戏按键和发送停止状态。`hide()` 或权限撤销不能反向打开面板。
- 用 `registerMessageHandler(ServerType.Xxx, handler)` 接收现有连接的数据，用 `registerConnectionReset()` 撤销草稿、pending、计时器与面板状态。新增运行态还要处理切世界/控制对象改变；不要缓存已失效实体或旧世界身份。
- CSS 类和自定义属性带玩法前缀，如 `.mob-pvp-scoreboard`、`--mob-pvp-accent`，避免覆盖公共 `.slot`、`button` 等选择器。CSS 放在本目录，由 `web/index.html` 在公共样式之后显式加载；模块自有共用样式可用相对路径 `@import`。

现有接入示例在 `waiting/room_config_feature.js`。`installWaitingRoomConfig({ manager, state, button, send, onOpen, registerMessageHandler, registerConnectionReset })` 返回 `{ panel, client }`，入口负责消息分发和重连清理；游戏主循环不负责表单细节。

## 可复用方法和接口

| 接口 | 用途 |
| --- | --- |
| `createRoomConfigClient({ send, onUpdate })` | 配置收发。调用 `request()` 查询，`apply(changes)` 提交，`handle(kind, data)` 接收，`reset()` 清理；从 `hasPending` 读取提交状态。 |
| `createRoomConfigPanel({ manager, state, onOpen, onApply, onRefresh })` | 创建受面板管理器控制的表单。`render(schema, state, sync)` 只更新数据，`setResult(result)` 显示回执，显式 `show/hide/toggle` 控制打开。 |
| `createRoomConfigMapPicker()` | `open({ mapPath, x, y })` 返回选点 Promise；`close()` 取消，`isOpen()` 查询。异步请求用 epoch 防止旧地图回包覆盖新界面。 |
| `featureAllowed(key, access)` / `FeatureAccess` | 读取当前会话、世界、实体身份下的特征权限。 |
| `loadMapResource()` / `rasterizeMinimapTerrain()` | 共用地图解码和缩略图渲染，不维护第二份地图规则。 |
| `loadVisualImage()` / `assignVisualImage()` | 使用统一 Canvas 贴图或位图资源，并处理资源就绪状态。 |

## 资源与验证

资源路径按 `web/assets/controllers/<controller_name>/...` 分组；跨玩法共用资源放 `web/assets/controllers/shared/`。公共生物、花瓣和通用 UI 图标仍保留原目录，不能因为某玩法使用它就搬入专属目录。SVG 只作为美术参考，新图应走现有 Canvas 离线几何目录；添加/迁移参考图后运行 `node tools/build_reference_textures.mjs`，并更新资源清单。不要手改生成的 `reference_texture_data.js`，也不要在运行时重新引入 SVG 解析。

移动模块时更新 ES module 相对导入、HTML/CSS 资源引用与 `tools/` 测试夹具。最小验证：

```powershell
node --check web/src/controllers/waiting/room_config_feature.js
node tools/test_room_config_client.mjs
node tools/test_room_config_feature.mjs
node tools/test_room_config_protocol.mjs
node tools/test_room_config_ui.mjs
node tools/test_panel_lifecycle.mjs
```

后两项运行隔离浏览器，验证桌面/移动端布局、只读模式、切换 controller 后字段更新、断线清理和 Esc/移动输入隔离。服务端约定见 [服务端 controller 规范](../../../src/Server/Game/controllers/README.md)。
