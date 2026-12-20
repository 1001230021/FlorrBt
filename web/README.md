# FlorrBt Web Client

附属玩法的 JS、CSS、界面入口和专属资源按 controller 分目录维护，见 [客户端 controller 规范](src/controllers/README.md)。房间配置代码位于 `src/controllers/shared/`，等待房装配入口位于 `src/controllers/waiting/`。

游戏、图鉴、花瓣卡片和地图使用 Canvas 绘制贴图。`assets/…svg`、`/data/tiles/…svg` 在运行时是绘图目录的键。原文件作为美术参考保留，客户端启动和绘制都不需要请求它们。

- 新增或修改参考图后，从仓库根目录运行 `node tools/build_reference_textures.mjs`，提交生成的 `web/src/reference_texture_data.js`。生成器和像素对照测试使用项目的 Playwright / Edge 环境，支持通过 `FLORRBT_BROWSER_EXECUTABLE` 指定浏览器。
- 普通贴图调用 `loadVisualImage(key)`。需要筛选图层、替换颜色或改变取景时，使用 `createReferenceTexture(key, options)`。有动画的部位分别绘制，缩放通过 `drawSpriteImage` 按设备像素重画。花瓣的卡片、单体、装备等变体集中在 `getPetalTexture`。
- `node tools/build_reference_textures.mjs --check` 检查参考图与绘图目录是否一致。`node tools/test_reference_textures.mjs` 对比整库图像，`node tools/test_animated_sprite_textures.mjs` 在禁止 SVG 请求时验证生物动画。

2026-11-01：视频参考 UI 的面板、卡片及动画已接入默认 `index.html`。
`reference.html`（也可使用 `refresh.html`）保留独立显示设置，用于比较；两者都已删除位置预测、外推和输入提前排帧。
详见 `docs/ui-motion-2026-11-01.md`。

视频参考版入口：`http://127.0.0.1:8080/reference.html`。
它与默认客户端共用协议 1.0.7、角色模拟和物品事务，调整视频中共有内容的布局、颜色、字号和默认视距。
参考版设置单独保存；登录页及设置页可返回原客户端。
服务器、账号、地图和花瓣内容仍来自 FBT。见 `docs/web-reference-2026-11-01.md`。

隔离联网验收：`node tools/check_reference_client.mjs --live`。需要已构建的 Debug 服务端及 Playwright/Edge，
脚本只复制静态地图素材，在 `artifacts/video-reference/session-*` 下创建测试账号与配置，退出时关闭本次进程。

Run the bridge and static server:

```powershell
node tools/web_client_server.js
```

Then open:

```text
http://127.0.0.1:8080
```

Environment overrides:

```powershell
$env:WEB_PORT = "8080"
$env:GAME_HOST = "127.0.0.1"
$env:GAME_PORT = "10012"
node tools/web_client_server.js
```
