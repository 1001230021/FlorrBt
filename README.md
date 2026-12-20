# FlorrBt（FBT）

[GitHub 仓库](https://github.com/1001230021/FlorrBt) · [构建与测试](https://github.com/1001230021/FlorrBt/actions/workflows/build-server.yml) · [架构说明](ARCHITECTURE.md) · [工程约定](AGENTS.md)

FlorrBt 是一款多人动作游戏。玩家在浏览器中控制花朵，配置花瓣，在不同地图和房间模式中战斗。C++ 服务端负责世界模拟、碰撞、战斗和账号状态。浏览器通过 Node.js 网关连接游戏服务端。

## 在 Windows 上运行开发版

以下命令都从仓库根目录执行。准备支持 v145 工具集和 C++20 的 Visual Studio、Windows SDK、Node.js，以及与 x64 构建匹配的 SFML 和 MySQL 开发库。仓库的路径模板以 SFML 3.1.0 和 MySQL 8.4.6 为例。默认本地账号使用 JSON，无需启动 MySQL 服务。

### 1. 配置本地路径和服务器

在 Developer PowerShell 中执行以下命令。已有的本地配置会保留。

```powershell
if (!(Test-Path .\FlorrBt.Dependencies.local.props)) {
    Copy-Item .\FlorrBt.Dependencies.example.props .\FlorrBt.Dependencies.local.props
}
if (!(Test-Path .\data\server.cfg)) {
    Copy-Item .\data\server.cfg.example .\data\server.cfg
}
```

编辑 `FlorrBt.Dependencies.local.props`，将 `SfmlRoot` 和 `MySqlRoot` 指向本机 SDK 根目录。该文件供 MSBuild 使用。检查 [本地配置模板](data/server.cfg.example) 中的端口和账号后端。模板默认关闭邮件。

### 2. 构建并启动游戏服务端

```powershell
msbuild .\FlorrBt.Server.vcxproj /m /p:Configuration=Debug /p:Platform=x64
if ($LASTEXITCODE -eq 0) { .\x64\Debug\FlorrBt.Server.exe }
```

也可在 Visual Studio 中打开 [FlorrBt.slnx](FlorrBt.slnx)。调试时请确认实际运行的文件路径。`START_SERVER.cmd` 优先通过 Release 启动器运行 Release 服务端，找不到该启动器时才选择 Debug。

### 3. 启动浏览器客户端

保持服务端运行，在另一个终端执行以下命令。

```powershell
node .\tools\web_client_server.js
```

打开 [本地游戏页面](http://127.0.0.1:8080/)。网关同时提供网页和 WebSocket 转发。能打开页面只说明网页服务可用。进入房间后才能确认游戏连接正常。

| 连接方向 | 默认地址 | 网关环境变量 |
| --- | --- | --- |
| 浏览器访问网关 | 127.0.0.1:8080 | `WEB_HOST`、`WEB_PORT` |
| 网关连接服务端 | 127.0.0.1:10012 | `GAME_HOST`、`GAME_PORT` |

修改 `data/server.cfg` 的 `set port` 后，在启动网关的终端同步设置 `$env:GAME_PORT` 并重启网关。页面能打开却无法进入游戏时，先检查服务端启动日志、端口和两端版本。

## 修改和验证

| 要修改的内容 | 入口 |
| --- | --- |
| 花朵、花瓣、生物与伤害结算 | [服务端实体](src/Server/Game/entities/) |
| 世界更新、碰撞与连接约束 | [gameworld.cpp](src/Server/Game/gameworld.cpp) |
| 房间玩法 | [服务端控制器](src/Server/Game/controllers/) 和 [客户端控制器](web/src/controllers/) |
| 剥离度与浓度场 | [状态定义](src/Server/Game/detachment.h) 和 [场模拟](src/Server/Game/systems/detachment_field.cpp) |
| 客户端、协议与绘制 | [游戏入口](web/src/game.js)、[协议](web/src/protocol.js)、[连接绘制](web/src/chain_renderer.js) |
| 回归测试 | [C++ 与 Web 测试](tests/) |

服务端控制台输入 `version` 可查看当前进程版本，输入 `perf worlds` 可查看各世界的耗时。排查模拟问题时参阅 [Tick 与计时模型](docs/tick-model-20261205.md)。

修改共享枚举后，运行以下命令并检查生成的 `web/src/generated_ids.js`，将对应变更一起提交。

```powershell
node .\tools\generate_shared_ids.js
```

本地可以复用 GitHub Actions 的工程约定检查和 Web 测试。

```powershell
node tools/test_engineering_contracts.mjs
node tools/check_source_hygiene.mjs
node --test "tests/web_bridge/*.test.mjs" "tests/web_client/*.test.mjs"
```

修改战斗或世界模拟后，重新构建并运行[对应的 C++ 测试](tests/runtime/)。聚合体网络和 Phantom Bandage 的回归用例见 [test_detachment.cpp](tests/runtime/test_detachment.cpp)。

只跑独立 C++ 测试时，无需配置服务端依赖。以下命令适用于 Visual Studio 生成器。

```powershell
cmake -S tests -B build/tests
cmake --build build/tests --config Debug
ctest --test-dir build/tests -C Debug --output-on-failure --no-tests=error
```

完整构建使用 [CMake 预设](CMakePresets.json)。准备好 SFML 3、Jansson 和平台依赖后运行以下命令。

```powershell
cmake --preset ci
cmake --build --preset ci --parallel 3
ctest --preset ci
```

独立测试由 [tests/CMakeLists.txt](tests/CMakeLists.txt) 注册，依赖服务端的测试由 [tests/RuntimeTests.cmake](tests/RuntimeTests.cmake) 注册。临时数据位于 `artifacts/test-runs/`，通过后自动清理，失败时保留供排查。详见[贡献指南](CONTRIBUTING.md)和[工具索引](tools/README.md)。

网关直接从 `data/` 提供地图和贴图。需要独立的静态资源包时运行 `node tools/generators/publish_web_data.mjs`，将 `build/web/data/` 作为静态站点的 `/data/` 目录发布。不要将整个服务端数据目录复制到静态站点。

## 协议与部署

客户端握手使用 [version.js](web/src/version.js) 中的三个版本字段。修改不兼容协议时，同步更新 [version.h](src/Shared/version.h)、客户端版本和 [CMake 项目版本](CMakeLists.txt)。一起部署服务端和网页资源，重启服务端并刷新浏览器。

生产环境请参考 [Windows 部署配置](deploy/windows/server.cfg.example) 和 [注册邀请码说明](docs/registration-invitations-20261205.md)。切换账号后端前先备份账号数据。不要提交本地配置、账号存档、邮件密码、RCON 密码或 API 密钥。
