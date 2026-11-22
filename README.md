# cpAnyPlayer

跨 Windows / Android / Linux 的视频播放器。
核心命题：**交互面必须一致，效果面允许分叉。**

- 交互面（输入、文本、焦点、反馈）由 **Qt 6 / QML** 统一；
- 效果面（解码、渲染、音频输出）由 **libmpv** 按平台独立适配；
- 业务代码不出现任何平台判断。

设计文档见 [`doc/`](doc/README.md)，其中
[`doc/13-design-review.md`](doc/13-design-review.md) 是设计冲突评审报告。

## 当前状态（v0.1 / Windows）

| 能力 | 状态 |
|---|---|
| 本地文件播放（libmpv gpu-next） | ✅ |
| 硬解（D3D11VA） | ✅ 自动 |
| **现代 MPC-HC 深色界面**（无菜单栏/状态栏、图标工具栏） | ✅ |
| 无系统窗口外壳（自绘标题栏、拖动/缩放/最大化） | ✅ |
| 高分屏（PerMonitorV2、125%–200% 分数缩放） | ✅ |
| 右侧可扩展面板（播放列表容器） | ✅ |
| 画面滤镜（上/下采样、锐化、去色带、色调映射…） | ✅ |
| **HDR10 直通**（Windows 原生 D3D11 窗口） | ✅ 实测 `pq\|bt.2020` |
| **Vulkan 渲染后端**（Windows `winvk`） | ✅ HDR10 直通 + `nvdec` 已验证 |
| 播放/暂停/进度/音量/静音/倍速 | ✅ |
| 记忆每个文件的播放位置 | ✅ |
| 键盘快捷键 + ActionMap + 上下文栈 | ✅ |
| 组件级输入作用域（每个控件管理自己的左键/右键/滚轮） | ✅ |
| 鼠标、触摸（长按=右键）、滚轮 | ✅ |
| 手柄（SDL3） | ✅ 可选编译（`-WithSDL3 $true`，已验证） |
| 文本输入（IME） | ✅ 使用 Qt 控件 |
| 拖放文件播放 | ✅ |
| 无 libmpv 时启动（Null 后端） | ✅ |
| Android APK（libmpv + GLES 输出） | ✅ 已在 x86_64 虚拟机验证真实播放 |

## 快速开始

```powershell
# 1. 安装依赖（Qt 6.8.3 + libmpv dev）
pwsh .\scripts\bootstrap.ps1

# 需要手柄时（SDL3）
pwsh .\scripts\bootstrap.ps1 -WithSDL3

# 2. 配置 + 构建 + 测试 + 平台检查
pwsh .\scripts\build.ps1 -Config Debug

# 带手柄
pwsh .\scripts\build.ps1 -Config Debug -WithSDL3 $true

# 3. 运行
$env:PATH = "D:\Tools\Qt\6.8.3\msvc2022_64\bin;" + $env:PATH
.\build\cpap_app.exe

# 或直接打开一个文件（冒烟测试）
.\build\cpap_app.exe .\samples\sample.mp4

# Vulkan 后端（默认 D3D11；HDR10 直通同样可用）
.\build\cpap_app.exe --vk .\samples\hdr10.mp4
```

### Android（无需 Android Studio）

```powershell
# 1. 一次性安装命令行工具链（JDK/SDK/NDK/Gradle/Qt Android kit）
pwsh .\scripts\bootstrap-android.ps1 -Abi x86_64

# 2. 构建 Debug APK（可直接安装）
pwsh .\scripts\build-android.ps1 -Abi x86_64

# 3. 连接设备/虚拟机后安装并启动
adb connect <VM_IP>:<PORT>
pwsh .\scripts\build-android.ps1 -Abi x86_64 -Install
```

详见 [doc/16-android.md](doc/16-android.md)。Android 使用 libmpv + GLES FBO 输出真实画面；
HDR 与零拷贝硬解仍待真机适配。

也可以手动：

```powershell
cmake -S . -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_PREFIX_PATH=D:/Tools/Qt/6.8.3/msvc2022_64
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## 默认操作

| 操作 | 键盘 | 鼠标 / 触摸 | 手柄 |
|---|---|---|---|
| 播放/暂停 | Space / K | **左键单击** | A |
| 快进/快退 5s | ← / → | 拖进度条 | 十字键 |
| 快进/快退 30s | Ctrl+← / → | — | LB / RB |
| 音量 | ↑ / ↓ | 滚轮 / 音量滑块 | 十字↑↓ |
| 静音 | M | 音量图标 | — |
| 全屏 | F11 / F / Alt+Enter | **左键双击** | Start |
| 上下文菜单 | Shift+F10 | **右键 / 触摸长按** | Y |
| 返回 | Esc | — | B |
| 打开文件 | Ctrl+O | 工具栏文件夹 / 拖放 | — |
| 选项 | Ctrl+, | 工具栏设置 | — |

**左键不再弹菜单**：单击播放/暂停，双击全屏，右键/长按才是菜单。
**绑定表没有平台列**：Android 接上键盘后 Alt+F4 同样生效，Windows 触屏长按同样弹菜单。

## 目录

```
src/core      纯 C++ 契约（无 Qt）
src/input     归一化输入、ActionMap、上下文栈、手势
src/player    PlayerService（Qt 门面）、IVideoPresenter
src/backend   null（演示）/ mpv（FBO 回退 + Windows 原生 HDR 窗口）
src/app       入口与 AppController
src/ui/qml    QML 界面（唯一的 UI 层）
doc/          设计文档
tests/        单元测试（无 Qt 依赖）
scripts/      依赖安装、构建、平台判断检查
```

## 许可

LGPL-2.1-or-later。第三方组件：
Qt 6（LGPLv3，动态链接）、libmpv（LGPL-2.1+，动态链接）、SDL3（zlib，可选）。
