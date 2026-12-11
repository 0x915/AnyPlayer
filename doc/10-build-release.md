# 10 · 构建与发布

## 1. 工具链

| 项 | 版本 | 说明 |
|---|---|---|
| 编译器 | MSVC 2022 (19.4x) | Windows |
| CMake | ≥ 3.24 | 已用 3.24.2 验证 |
| 生成器 | Ninja | 快速增量 |
| C++ 标准 | C++20 | |
| Qt | **6.8.3 LTS**，`msvc2022_64` | LGPLv3，动态链接 |
| FFmpeg | 8.x（`--disable-gpl`） | LGPL-2.1+，动态链接 |
| libplacebo | 7.x（clang-cl 构建，内部静态链 glslang） | LGPL-2.1+，动态链接 |
| libass + 字体栈 | libass 0.17 / freetype / harfbuzz / fribidi / libunibreak | ISC / FTL / MIT / LGPL-2.1+ |
| SDL3 | ≥ 3.2 | zlib，仅手柄（可选） |

## 2. 依赖获取策略

| 依赖 | 方式 | 位置 |
|---|---|---|
| Qt | `scripts/bootstrap.ps1` → `aqtinstall` | `D:\Tools\Qt\6.8.3\msvc2022_64` |
| FFmpeg + libplacebo | `scripts/fetch-native-deps.ps1`（自动下载/构建） | `third_party/deps/ffmpeg`、`third_party/deps/libplacebo` |
| 字幕栈 | `scripts/build-subtitle-deps.ps1`（meson 构建 DLL） | `third_party/deps/subtitle/{include,lib,bin}` |
| SDL3 | 官方 prebuilt `SDL3-devel-3.2.10-VC.zip`（`scripts/bootstrap.ps1 -WithSDL3`） | `third_party/sdl3` |

**原则：** 依赖不提交到仓库；`third_party/` 在 `.gitignore` 中，只保留 `README.md`。
**可重现：** `scripts/bootstrap.ps1` 必须能在干净机器上一键完成。

## 3. CMake 选项

| 选项 | 默认 | 说明 |
|---|---|---|
| `CPAP_WITH_FFMPEG_PIPELINE` | `ON` | 关闭则只有 `NullPlayer`（演示兜底） |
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
├─ avcodec-62.dll / avformat-62.dll / ... （FFmpeg）
├─ libplacebo-387.dll / ass-9.dll / freetype.dll / harfbuzz.dll / fribidi-0.dll
└─ SDL3.dll                      （若启用）

bin/              ← 发行版镜像（与发布包结构完全一致）
├─ cpap_app.exe
├─ Qt6*.dll、d3dcompiler_47.dll、dxcompiler.dll ...
├─ platforms/ qml/ imageformats/ iconengines/ tls/ ...
└─ FFmpeg / libplacebo / libass 等运行库（见上）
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
- 管线运行库（FFmpeg / libplacebo / libass 及其依赖）由 CPAP_PIPELINE_RUNTIME_DLLS 列表一并拷贝；SDL3 可选。

### 6.1 发行版镜像目录 `bin/`

| 项 | 说明 |
|---|---|
| 位置 | `${CMAKE_SOURCE_DIR}/bin`，由缓存变量 `CPAP_DIST_DIR` 覆盖 |
| 开关 | `-DCPAP_SYNC_DIST=OFF` 可关闭 |
| 同步时机 | **每次** `cmake --build`（ALL 目标 `cpap_dist`，每次构建都会执行） |
| 同步内容 | 最新 `cpap_app.exe`、`windeployqt` 完整输出（Qt DLL/插件/QML）、管线运行库、SDL3 DLL |
| 缺文件自愈 | 只删掉 `bin/` 里的某个 DLL 后重新构建即可补齐 |
| Debug 构建 | 默认**不**同步，避免调试版 exe / `*d.dll` 混进发行镜像（`-DCPAP_SYNC_DIST_DEBUG=ON` 可强制） |
| 版本控制 | 已在 `.gitignore` 忽略 |

> 单独执行同步：`cmake --build build-release --target cpap_dist`。
> 需要干净的发行包时，用 Release 构建后直接压缩 `bin/` 即可。

需要手动部署到发布包时：

```powershell
windeployqt --qmldir src/ui/qml bin/cpap_app.exe
# 管线运行库由 Release 构建自动同步（cpap_dist 目标）；SDL3 手动拷：
Copy-Item third_party/sdl3/bin/SDL3.dll bin/
```

发布包结构：

```
cpAnyPlayer-0.1.0-win64/
├─ cpAnyPlayer.exe
├─ Qt6*.dll
├─ FFmpeg / libplacebo / libass 运行库
├─ SDL3.dll
├─ platforms/qwindows.dll
├─ qml/
├─ licenses/
│  ├─ Qt-LGPL-3.0.txt
│  ├─ FFmpeg-LGPL-2.1.txt
│  ├─ libplacebo-LGPL-2.1.txt
│  ├─ libass-ISC.txt
│  └─ SDL3-zlib.txt
└─ README.txt
```

### 6.2 运行期诊断开关

排查「CPU 占用高 / 画面异常 / 渲染路径差异」时，可用环境变量切换 NativePipeline 的行为：

```powershell
# 强制走 CPU 回读路径（排查零拷贝/D3D11 问题）
$env:CPAP_FORCE_READBACK = "1"
# 强制 SDR（关闭 HDR 交换链，排查色调映射与显示器能力协商）
$env:CPAP_FORCE_SDR = "1"
# 换成 Qt 的 Vulkan 场景图后端（等价于启动参数 --rhi=vulkan；视频会回落 CPU 回读）
$env:QSG_RHI_BACKEND = "vulkan"
# 恢复「崩溃时弹 Windows 错误报告/调试器」的默认行为
$env:CPAP_CRASH_DIALOG = "1"
# 视频渲染超采样倍数：纹理按 N 倍分辨率渲染
$env:CPAP_RENDER_SCALE = "1.5"
# 字幕单独超采样（默认 2.0）
$env:CPAP_SUBTITLE_SCALE = "2"
# 每帧打印丢帧 + 渲染耗时分解（字幕/渲染/完成），排查卡顿掉帧
$env:CPAP_RENDER_DEBUG = "1"

bin\cpap_app.exe "影片.mkv"
```

**启动参数**（渲染接口）：默认由平台选最合适的后端（Windows → D3D11，可零拷贝），
需要时用 `--rhi` 强制覆盖，优先级高于 `QSG_RHI_BACKEND`：

```powershell
bin\cpap_app.exe --rhi=vulkan "影片.mkv"   # 强制 Vulkan
bin\cpap_app.exe --rhi=auto   "影片.mkv"   # 平台默认
```

取值：`auto` / `d3d11` / `d3d12` / `vulkan` / `opengl` / `metal` / `null`。

**崩溃诊断**：默认不弹 Windows「程序已停止工作」对话框，异常直接打印到命令行，
同时写 `%LOCALAPPDATA%\cpap\cpAnyPlayer\logs\crash-<时间戳>.txt`（双击启动也能查）。
内容含异常码、访问冲突的读/写与目标地址、DbgHelp 解析的调用栈：

```
[cpap] ==== 崩溃 ====
[cpap] 异常 0xC0000005 (EXCEPTION_ACCESS_VIOLATION)
[cpap] 地址 00007FF7700F5519 线程 21012
[cpap] 访问冲突：读取 0xffffffffffffffff
[cpap] 调用栈：
  #00 0x00007ff7700f5519 cpap_app!cpap::ui::UiProperties::~UiProperties+0x3e
  ...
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
3. **看渲染路径**：对比 `CPAP_FORCE_READBACK=1`（CPU 回读）与默认零拷贝的占用差异。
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

`scripts/check-no-platform.ps1` 校验 C2 / ADR-019：上层不得直接使用系统接口，
平台能力必须通过 `cpap::Platform`。

| 规则 | 内容 |
|---|---|
| A 平台判断 | `_WIN32`、`Q_OS_*`、`QSysInfo`、`Qt.platform.os`、`__ANDROID__` / `__linux__` / `__APPLE__` |
| B 系统头文件 | `windows.h`、`qt_windows.h`、`dwmapi`、`dxgi`、`d3d11/12`、`shellapi`、`shlobj`、`jni.h`、`unistd.h`、`android/`、`sys/` … |
| C 系统环境变量 | `LOCALAPPDATA`、`USERPROFILE`、`ProgramFiles`、`SystemRoot` … |
| D 平台集成 API | `QJniObject`、`QJniEnvironment`、`QNativeInterface`、`winId()`、`fromWinId`、`JavaVM`、`QStandardPaths`、`QStorageInfo` |
| E QML 平台类型 | `D3d11*`、`VideoTextureItem`、`ANativeWindow` 等平台专有类型名 |

扫描范围：`src/core`、`src/app`、`src/remote`、`src/input`、`src/player`、`src/ui`、
`src/pipeline/{include,ffmpeg,vulkan,subtitle}`。

**不扫描**（平台适配层）：`src/platform/**`、`src/backend/**`、
`src/pipeline/platform/**`、`src/input/sdl3/**`。

**例外白名单**：

| 文件 | 原因 |
|---|---|
| `src/core/include/cpap/core/export.h` | `_WIN32` 仅用于 `__declspec(dllexport)` |

## 10. Android / Linux（后续）

| 平台 | 工具链 | 关键点 |
|---|---|---|
| Android | NDK r27 + Qt for Android | 与 Windows 同一套 NativePipeline（`AHardwareBuffer` 垫片待真机验证） |
| Linux | GCC 13 / Clang 18 + CMake | PipeWire、VA-API 开发包 |

**要求：** CMake 中平台相关代码只允许出现在 `src/platform/<os>/CMakeLists.txt`，由顶层 `if()` 引入。业务目标不加平台分支。
