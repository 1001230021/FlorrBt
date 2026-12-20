# 附属玩法资源

新增玩法专属美术或音频放在 `<controller_name>/`，目录名对应 `world_controller.<controller_name>` 的后缀，例如 `mob_pvp/`、`ant_kingdom/`。多个玩法实际共用的资源放 `shared/`。

玩法 JS/CSS 与界面模块放在 [`web/src/controllers/<controller_name>/`](../../src/controllers/README.md)，不放进本目录。目前已拆出的资源是房间配置的 JS/CSS，现有玩法继续复用公共生物、花瓣和 UI 贴图，无需复制一套美术。

SVG 保留为美术参考，客户端绘制通过统一 Canvas 贴图入口；新增或迁移参考图后更新资源清单，并运行 `node tools/build_reference_textures.mjs` 重建离线几何目录。公共实体素材继续保留在公共目录。
