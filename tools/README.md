# 工具索引

以下命令均从仓库根目录运行。已有脚本保持原入口，CI 自动发现 `tools/test_*.mjs`，新脚本默认进入快速组。

| 职责 | 入口 |
| --- | --- |
| 版本、C++ 源文件、资源引用校验 | `node tools/ci/check_project_inputs.mjs` |
| 生成客户端地图资源 | `node tools/generators/publish_web_data.mjs` |
| 共享枚举 | `node tools/generate_shared_ids.js --check` |
| 主题贴图与演示地图 | 先运行 `node tools/build_garden_terraces.mjs`，再运行 `node tools/build_garden_delta.mjs` |
| 本地网关 | `node tools/web_client_server.js` |
| 预览旧测试目录 | `./tools/dev/clean_test_outputs.ps1` |

## 回归脚本

使用 Node.js 24 和 Chrome 或 Edge。Windows 上用 VS Developer PowerShell 运行需要 CMake 的测试。非默认浏览器路径可通过环境变量 `FLORRBT_BROWSER_EXECUTABLE` 指定。

```powershell
npm install --prefix build/render-qa --no-save --no-audit --no-fund @napi-rs/canvas@1.0.13 playwright-core@1.64.1
node tools/ci/run_ci_tests.mjs fast
node tools/ci/run_ci_tests.mjs browser
node tools/ci/run_ci_tests.mjs native
```

各脚本单独运行并在 `artifacts/ci/` 保存日志。需要浏览器、像素校验或原生编译的脚本在[分组表](ci/run_ci_tests.mjs)登记。手动预览服务 `test_death_visual_server.mjs` 会持续监听，单独启动。

## 静态地图

修改根目录 `data/maps` 和 `data/tiles` 中的共享资源。在[清单](generators/web_data_manifest.json)登记入口地图、独立图集和额外图像。发布工具沿 TMJ 和 TSJ 引用收集资源，保留 `web/data` 中专属的训练地图和图集。新增或修改 SVG 后依次运行以下命令，更新 Canvas 绘图目录并核对贴图。

```powershell
node tools/build_reference_textures.mjs
node tools/ci/check_project_inputs.mjs
node tools/test_reference_textures.mjs
node tools/generators/publish_web_data.mjs
```

静态站点使用 `build/web/data` 的完整内容。发布工具发现输出目录残留旧文件会停止，请先核对并移走旧输出。

## 清理

清理脚本默认只列出超过一周的旧测试目录。加 `-IncludeFailed` 才包含已保留的失败现场。确认清单后在 Windows PowerShell 7 中加 `-Apply` 才会移入回收站。链接、出现未知文件类型的目录及最近修改过的目录都会跳过。
