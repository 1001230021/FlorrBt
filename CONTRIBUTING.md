# FlorrBt 开发与提交

从仓库根目录执行以下命令。先阅读 [AGENTS.md](AGENTS.md)、[架构说明](ARCHITECTURE.md)和[不变量](INVARIANTS.md)。用 `git status -sb` 核对已有修改，按职责拆分提交，避免把运行配置和产物一起提交。

## 本地检查

```powershell
node tools/generate_shared_ids.js --check
node tools/check_source_hygiene.mjs --pending
node tools/check_client_deps.mjs
node tools/ci/check_project_inputs.mjs
node --test "tests/web_bridge/*.test.mjs" "tests/web_client/*.test.mjs"
python -m unittest discover -s tests -p "test_*.py"
```

渲染和浏览器脚本的准备步骤见[工具索引](tools/README.md)。共享枚举变化时运行 `node tools/generate_shared_ids.js` 并检查差异。

## C++ 构建

使用 CMake 3.24 以上版本和 C++20。保留 Visual Studio 原生工程入口。MSBuild 的本机路径写入 `FlorrBt.Dependencies.local.props`，CMake 的本机配置写入 `CMakeUserPresets.json` 或通过命令行传入 `SFML_DIR` 和 `jansson_DIR`。

| 预设 | 用途 | 构建目录 |
| --- | --- | --- |
| debug | 调试 | build/debug |
| dev | 日常调试，ServerCore 启用标准库预编译头 | build/dev |
| release | 优化构建 | build/release |
| ci | 服务端与完整测试 | build/ci |

```powershell
cmake --preset ci
cmake --build --preset ci --parallel 3
ctest --preset ci
```

日常修改只构建需要的目标。首次使用或依赖路径变化时执行配置命令。

```powershell
cmake --preset dev
cmake --build --preset dev --parallel 3
cmake --build --preset test --parallel 3
ctest --preset test
```

预设 `test` 只构建并运行 `runtime_repairs`。定位问题时可在仓库根目录给测试程序传入用例名片段，例如多配置生成器下的 `build/dev/Debug/FlorrBt_RuntimeTests.exe OrderedTick`。单配置生成器的程序位于 `build/dev/`。未匹配用例会返回失败。完整回归仍使用 `ci`。

### 低内存 Linux 构建

在 Debian 或 Ubuntu 用户空间中准备支持 C++20 的编译器、Git、CMake 3.24 及以上版本，以及 [CI 的 Linux 依赖](.github/workflows/build-server.yml)。首次配置需要联网获取 curl，缺少 SFML 3 时还会下载 SFML。建议在 Linux 文件系统内构建。

```sh
cmake --preset release -B build/phone -DFLORRBT_WITH_MYSQL=OFF -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG"
cmake --build build/phone --target FlorrBt_Server --parallel 1
```

上述命令适合先验证服务端能否编译，关闭了 MySQL 后端。需要连接 MySQL 时安装开发库并重新配置为 `-DFLORRBT_WITH_MYSQL=ON`。只验证标准库测试时可以独立构建，省去 SFML、TMJ 和网络传输依赖。

```sh
cmake -S tests -B build/phone-tests
cmake --build build/phone-tests --parallel 1
ctest --test-dir build/phone-tests --output-on-failure
```

### 后端拆分约定

- 修改配置默认值时编辑 `src/Shared/config/*_defaults.inc`，修改注册项时编辑 `*_entries.inc`。新增配置还要在对应的 `*_config.h` 声明。默认值可能引用更早的变量，保留 `config_defaults.cpp` 的初始化顺序。
- 协议类型声明和编解码实现分别位于 `src/Shared/protocol/*.h` 和 `*_codec.cpp`。仅调整实现时避免改动公共头。独立测试工程通过 `FlorrBt_TestShared` 链接这些实现。
- 新增行为优先放进相应职责的实现文件。跨文件复用的私有声明放在同模块的 `*_internal.h`，避免其他模块引用。检查大型文件时以职责、修改频率和实际编译依赖为依据。
- 新增生产源文件时同步更新原生工程和筛选器。向 CMake File API 请求 `codemodel-v2` 并配置后，可运行 `node tools/ci/check_project_inputs.mjs --cmake=build/dev` 核对源文件清单，构建目录需提供 Release 配置。

Windows 可在配置命令中附加 `-A x64`。本地只用 JSON 时可附加 `-DFLORRBT_WITH_MYSQL=OFF`。GitHub 上的依赖安装和平台参数见[工作流](.github/workflows/build-server.yml)。

新增源码时同步更新所属的 Visual Studio 工程。新增运行时测试时更新 [RuntimeTests.cmake](tests/RuntimeTests.cmake)，新增可执行测试目标时同步更新 `ci` 构建预设。耗时用例可用测试程序的名称过滤参数复现，再跑完整套件。

## 合并与发布

PR 说明行为变化、验证结果和兼容性。CI 在推送、PR 和手动触发时构建 Windows、Linux 服务端，生成测试报告、静态资源和服务端包。包内 `SHA256SUMS` 用于检查解压后的文件。服务端数据来自提交中的 `data/`，默认配置来自示例。发布前请确认对应提交的所有检查都通过。
