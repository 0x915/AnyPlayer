# 10 · 构建与发布

## 1. 工具链

| 项 | 版本 | 说明 |
|---|---|---|
| 编译器 | MSVC 2022 (19.4x) | Windows |
| CMake | ≥ 3.24 | 已用 3.24.2 验证 |
| 生成器 | Ninja | 快速增量 |
| C++ 标准 | C++20 | |
| Qt | **6.8.3 LTS**，`msvc2022_64` | LGPLv3，动态链接 |
| libmpv | ≥ 0.38（`mpv-dev-x86_64-*.7z`） | LGPL-2.1+，动态链接 |
| SDL3 | ≥ 3.2 | zlib，仅手柄（可选） |

## 2. 依赖获取策略

| 依赖 | 方式 | 位置 |
|---|---|---|
| Qt | `scripts/bootstrap.ps1` → `aqtinstall` | `D:\Tools\Qt\6.8.3\msvc2022_64` |
| libmpv | 手动/脚本下载 `mpv-dev`，解压到 `third_party/mpv` | `third_party/mpv/include`、`lib`、`bin` |
| SDL3 | 官方 prebuilt `SDL3-devel-3.2.10-VC.zip`（`scripts/bootstrap.ps1 -WithSDL3`） | `third_party/sdl3` |

**原则：** 依赖不提交到仓库；`third_party/` 在 `.gitignore` 中，只保留 `README.md`。
**可重现：** `scripts/bootstrap.ps1` 必须能在干净机器上一键完成。

## 3. CMake 选项

| 选项 | 默认 | 说明 |
|---|---|---|
| `CPAP_WITH_MPV` | `ON`（若找到 libmpv） | 关闭则只有 `NullPlayer` |
| `CPAP_WITH_SDL3` | `ON`（若网络可用） | 关闭则无手柄 |
| `CPAP_BUILD_TESTS` | `ON` | 单元测试 |
| `CPAP_WARNINGS_AS_ERRORS` | `OFF`（CI 中 `ON`） | |

## 4. 构建命令

> 脚本需要 **PowerShell 7**（`pwsh`）。Windows PowerShell 5.1 不支持脚本中的 7.0 语法。

```powershell
# 一次性
pwsh .\scripts\bootstrap.ps1

# 配置 + 构建 + 测试
pwsh .\scripts\build.ps1 -Config Debug
pwsh .\scripts\build.ps1 -Config Release

# 或手动
cmake -S . -B build -G Ninja `
  -DCMAKE_PREFIX_PATH="D:/Tools/Qt/6.8.3/msvc2022_64" `
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

## 5. 产物

```
build/            （Debug）
build-release/    （Release）
├─ cpap_app.exe
├─ Qt6*.dll / platforms/ / qml/ ...
├─ mpv-2.dll / libmpv-2.dll      （若启用）
└─ SDL3.dll                      （若启用）

bin/              ← 发行版镜像（与发布包结构完全一致）
├─ cpap_app.exe
├─ Qt6*.dll、d3dcompiler_47.dll、dxcompiler.dll ...
├─ platforms/ qml/ imageformats/ iconengines/ tls/ ...
└─ libmpv-2.dll                  （若启用）
```

> Windows 构建在链接后会自动执行 `windeployqt`，把 Qt DLL、插件和 QML 模块
> 部署到 exe 同级目录；程序启动时把 `<exe>/qml` 加入 QML import path。
> 因此 `build/cpap_app.exe` 可直接运行，**无需把 Qt 的 bin 目录加入 PATH**。
>
> 另有一个 `bin/` 目录与发布包结构一致：每次构建都会把最新的 `cpap_app.exe`
> 与全部运行期依赖同步进去。直接双击 `bin\cpap_app.exe` 即可运行，也便于打包。

## 6. 部署（Windows）

自动部署（默认行为，见 `src/CMakeLists.txt` 的 POST_BUILD）：

- `windeployqt --qmldir src/ui/qml <exe>` 部署 Qt 运行库与 QML 模块；
- `main.cpp` 启动时 `engine.addImportPath(applicationDirPath() + "/qml")`；
- **不生成 `qt.conf`**（保留 Qt 默认插件搜索路径，测试的 offscreen 插件才能加载）；
- 已有的 mpv / SDL3 DLL 拷贝步骤保持不变。

### 6.1 发行版镜像目录 `bin/`

| 项 | 说明 |
|---|---|
| 位置 | `${CMAKE_SOURCE_DIR}/bin`，由缓存变量 `CPAP_DIST_DIR` 覆盖 |
| 开关 | `-DCPAP_SYNC_DIST=OFF` 可关闭 |
| 同步时机 | **每次** `cmake --build`（ALL 目标 `cpap_dist`，每次构建都会执行） |
| 同步内容 | 最新 `cpap_app.exe`、`windeployqt` 完整输出（Qt DLL/插件/QML）、mpv/SDL3 DLL |
| 缺文件自愈 | 只删掉 `bin/` 里的某个 DLL 后重新构建即可补齐 |
| Debug 构建 | 默认**不**同步，避免调试版 exe / `*d.dll` 混进发行镜像（`-DCPAP_SYNC_DIST_DEBUG=ON` 可强制） |
| 版本控制 | 已在 `.gitignore` 忽略 |

> 单独执行同步：`cmake --build build-release --target cpap_dist`。
> 需要干净的发行包时，用 Release 构建后直接压缩 `bin/` 即可。

需要手动部署到发布包时：

```powershell
windeployqt --qmldir src/ui/qml bin/cpap_app.exe
Copy-Item third_party/mpv/mpv-2.dll bin/
Copy-Item third_party/sdl3/bin/SDL3.dll bin/
```

发布包结构：

```
cpAnyPlayer-0.1.0-win64/
├─ cpAnyPlayer.exe
├─ Qt6*.dll
├─ mpv-2.dll
├─ SDL3.dll
├─ platforms/qwindows.dll
├─ qml/
├─ licenses/
│  ├─ Qt-LGPL-3.0.txt
│  ├─ mpv-LGPL-2.1.txt
│  └─ SDL3-zlib.txt
└─ README.txt
```

### 6.2 运行期诊断开关

排查「CPU 占用高 / 画面异常 / 渲染后端差异」时，可用环境变量覆盖 mpv 选项（仅在 `mpv_initialize` 之前生效）：

```powershell
# 关闭硬件解码（对比软解/硬解的 CPU 差异）
$env:CPAP_MPV_OPT = "hwdec=no"
# 强制指定硬解，避免 auto-safe 在部分显卡上退回软解
$env:CPAP_MPV_OPT = "hwdec=d3d11va"
# 排查抖动/掉帧时常用的组合
$env:CPAP_MPV_OPT = "hwdec=d3d11va;d3d11-flip=yes;video-sync=display-resample"
# 切换 GPU 后端（等价于 设置 → 渲染 API，但可绕过已保存设置）
$env:CPAP_MPV_GPU = "vulkan"    # 或留空使用 D3D11

bin\cpap_app.exe "影片.mkv"
```

定位 CPU 占用的顺序：

0. **先看日志文件**：发行版没有控制台，日志写在
   `%LOCALAPPDATA%\cpap\cpAnyPlayer\logs\cpap.log`（每次启动重写）。
   播放时每 5 秒会有一行 `[stats]`，形如：
   ```
   [INFO ][stats] hwdec=d3d11va vo=gpu-next api=d3d11/d3d11 sync=audio interp=yes \
   vfps=23.98 dfps=120.00 drop=0 mistimed=0 decdrop=0 pix=d3d11 1920x1080 cpu=3.1%
   ```
   - `hwdec` 为 `(none)` / `no` → 在跑软解，基本上就是 CPU 高的原因；
   - `interp=yes` → 插帧开启，帧数会按刷新率放大（24fps@120Hz = 5 倍）；
   - `drop` / `mistimed` / `decdrop` 不为 0 → 渲染跟不上；
   - `cpu=` 是「单核百分比」，除以核心数才是任务管理器里的数值。
1. **看硬解是否生效**：`设置 → 信息 → 媒体信息` 里的「硬解」；或日志里的 `hwdec: d3d11va`。
   若是 `(none)` / `no`，说明退回了软解，用上面的 `hwdec=d3d11va` 试。
2. **看是否在解码之外**：暂停后 CPU 应回落到接近 0；不回落则用任务管理器的
   「详细信息 → 分析等待链」或 Process Explorer 看具体线程。
3. **看渲染后端**：同一文件对比 `CPAP_MPV_GPU=vulkan` 与默认 D3D11 的占用。
4. 进度条缩略图使用第二路解码器，**只在首次悬停时才启动**；如果从未用过预览，
   它不会占用任何解码资源。

## 7. 版本

| 项 | 规则 |
|---|---|
| 语义化版本 | `MAJOR.MINOR.PATCH` |
| 来源 | CMake `project(VERSION)`，编译期注入 `CPAP_VERSION` |
| 关于页 | 显示版本 + git 短哈希（若可用） |
| 升级 | 设置页“检查更新”不做（v0.1） |

## 8. CI（计划）

```yaml
# .github/workflows/windows.yml（示意）
jobs:
  build:
    runs-on: windows-latest
    steps:
      - checkout
      - run: choco install qt6? # 实际用 aqtinstall
      - run: ./scripts/bootstrap.ps1
      - run: ./scripts/build.ps1 -Config Release
      - run: ./scripts/check-no-platform.ps1
      - run: ctest --test-dir build --output-on-failure
      - uses: actions/upload-artifact
```

**必须通过的检查：**

| 检查 | 命令 |
|---|---|
| 构建 | `cmake --build` |
| 单元测试 | `ctest` |
| 平台判断 | `scripts/check-no-platform.ps1` |
| QML 语法 | `qmllint src/ui/qml` |

## 9. 平台判断检查

```powershell
# scripts/check-no-platform.ps1（核心逻辑）
$roots = @('src/core','src/input','src/player','src/ui')
$pattern = '_WIN32|Q_OS_|QSysInfo|Qt\.platform\.os|__ANDROID__|__linux__'
$files = Get-ChildItem -Path $roots -Recurse -File -Include *.cpp,*.h,*.hpp,*.qml
$bad = $files | Select-String -Pattern $pattern
if ($bad) { $bad; exit 1 }
```

**例外白名单**（需在脚本中显式列出并注释原因）：

| 文件 | 原因 |
|---|---|
| `src/core/include/cpap/core/export.h` | `_WIN32` 仅用于 `__declspec(dllexport)` |
| `src/app/main.cpp` | 单实例、DPI 初始化（v0.2 移入 `platform/`） |

## 10. Android / Linux（后续）

| 平台 | 工具链 | 关键点 |
|---|---|---|
| Android | NDK r27 + Qt for Android | `SurfaceView` JNI；mpv 需 NDK 构建 |
| Linux | GCC 13 / Clang 18 + CMake | PipeWire、VA-API 开发包 |

**要求：** CMake 中平台相关代码只允许出现在 `src/platform/<os>/CMakeLists.txt`，由顶层 `if()` 引入。业务目标不加平台分支。
