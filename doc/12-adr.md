# 12 · 架构决策记录（ADR）

> 每条记录：背景 → 决策 → 后果 → 被否方案。
> 修改已接受的 ADR 必须新增一条，而不是改写历史。

---

## ADR-001 · GUI 框架选用 Qt 6.8 LTS + QML

**背景**
需要一套在 Windows / Android / Linux 上都成熟、且能把输入与文本输入差异收敛掉的 GUI 框架。

**硬指标**
1. 输入归一化完整（逻辑键/物理键/修饰键/5 键鼠标/横滚/hover/多指触摸/cancel/笔压）；
2. 手势可统一（长按阈值可配）；
3. IME 全链路（组合串、候选窗定位、`deleteSurroundingText`、全屏编辑）；
4. 能把原生视频平面**让位**给外部渲染器；
5. 焦点/无障碍/剪贴板/拖放/DPI。

**决策**
Qt 6.8 LTS（`msvc2022_64`），UI 全部用 QML。

**理由**
唯一在 1–5 全部通过、且三平台成熟度都高的候选。
Flutter 在 1/3 上更强，但在 Windows/Linux 上没有稳定的原生子表面，且渲染器不可替换（见 ADR-007）。
SDL3 在 1 上最强，但 3 不成立（无候选窗定位），直接出局。

**后果**
- 包体较大（Qt 运行库约 60–80MB）；
- QML + C++ 双语言；
- 必须强制 OpenGL RHI（mpv render API 限制），见 ADR-007。

**被否**
| 方案 | 否决原因 |
|---|---|
| Flutter | Windows/Linux 无原生平面；渲染器不可接管；桌面生态弱 |
| Compose Multiplatform | 桌面输入事件不全；无手柄；原生平面弱 |
| SDL3 + RmlUi/ImGui | 无 IME 候选窗、无无障碍 |
| Electron/Tauri | 延迟、HDR、原生平面全不达标 |
| 三套原生 UI | 违背“业务代码不关心平台”的核心命题 |

---

## ADR-002 · 交互面 / 效果面分层

**背景**
用户对“操作”和“结果”的感知不同：操作必须一致，结果允许分叉。

**决策**
以“用户能否表达意图”为判据切分：
- 交互面（输入、文本、焦点、反馈）→ 框架，必须一致；
- 效果面（解码、渲染、音频、HDR）→ 自研/库，允许分叉。

**后果**
- 两份选型相互独立；
- 契约只有 `PlayerCommand` + `PlayerStatus`；
- 同名功能被切两半（如“音量”），必须在评审时注意。

**被否**
“整体统一”或“整体分叉”：前者不可能（HDR/音频必须分平台），后者会让 UI 出现平台分支。

---

## ADR-003 · 输入只归一化到设备类别，禁止平台判断

**背景**
平台惯例（Android 无 Alt+F4、Windows 触屏无右键）不是能力边界。

**决策**
- `InputEvent` 只含 `DeviceClass`；
- 能力由运行时 `DeviceProfile` 决定，只影响提示与尺寸；
- 业务代码禁止 `#ifdef` / `QSysInfo` / `Qt.platform.os`，CI 强制。

**后果**
- Android 接键盘可用 Alt+F4；
- Windows 触屏长按 = 右键；
- 系统保留键（Home/Recents）作为“缺口”上报，绑定仍保留。

**被否**
“按平台建绑定表”：会产生三份真相，且新增设备组合时指数爆炸。

---

## ADR-004 · 手柄：桌面 SDL3，Android 原生

**背景**
Qt Gamepad 在 Qt 6 已移除；Flutter/Compose 无内置；SDL3 有标准布局但 Android 依赖 `SDLActivity`。

**决策**
- `IGamepadSource` 契约（纯 C++）；
- Windows/Linux：`Sdl3GamepadSource`；
- Android：`AndroidGamepadSource`（`InputDevice`/`MotionEvent`）。

**后果**
- 契约统一，适配器可分叉；
- 需要维护两份映射表（约 200 行/份）；
- 按键标签通过 `GamepadType` 区分 Xbox/PlayStation。

**被否**
- 三平台各写原生（桌面重复劳动）；
- 只用 SDL3（Android 需要嵌入 SDL 的 Java 层，与 Qt Activity 冲突）。

---

## ADR-005 · 文本输入只使用框架控件

**背景**
自研文本编辑必然破坏 CJK IME。

**决策**
只使用 Qt Quick 的 `TextInput`/`TextField`/`TextArea`，通过 `CpapTextField` 包装。
文本上下文独占键盘，只放行 `Esc/Enter/Tab`。

**后果**
- IME 由 Qt 平台插件保证；
- 自定义外观受限（但可通过 `background`/`font` 定制）；
- 12 条验收清单成为框架选型的否决项。

**被否**
自绘文本控件、ImGui 输入框、SDL 文本编辑（无候选窗定位）。

---

## ADR-006 · 媒体引擎使用 libmpv

**背景**
需要解码、硬解、渲染、色彩管理、字幕、A/V 同步、三平台音频后端。

**决策**
libmpv ≥ 0.38，`vo=libmpv`（render API）或 `wid`。

**理由**
这些能力自研需要 5–10 人年；mpv 已成熟且许可为 LGPL-2.1+。

**后果**
- 依赖 `mpv-2.dll`；
- 行为受 mpv 版本影响，需锁定版本；
- GPL-only 功能必须关闭（`-Dgpl=false`）。

**被否**
| 方案 | 原因 |
|---|---|
| FFmpeg + 自研渲染 | 工作量巨大，色彩/同步易错 |
| libvlc | 更重，嵌入复杂 |
| 平台原生播放器（MF/ExoPlayer/GStreamer） | 三套行为，难以统一状态契约 |
| Qt Multimedia | 格式支持弱，HDR/硬解控制不足 |

---

## ADR-007 · v0.1 视频走 render context → Qt FBO；HDR 延后

**背景**
“HDR 直通”需要 10bit + PQ + BT.2020 的交换链，而 Qt 的合成器是 8bit sRGB。
同时“UI 叠加在视频上”在 Windows 上与“独立视频平面”冲突（子 HWND 在上）。

**决策**
- v0.1：`MpvFboPresenter`，mpv 渲染进 Qt 的 FBO → SDR + tone mapping，UI 叠加自由；
- v1.0：新增 `MpvNativeWindowPresenter`（Windows `wid` / Android `SurfaceView`），提供 HDR 直通；
- 接口 `IVideoPresenter` 预留，UI 不感知。

**后果**
- v0.1 没有 HDR 直通（明确写入非目标）；
- Windows 打开 HDR 后，UI 控件不能压在视频上（放在视频外）；
- 强制 Qt 使用 OpenGL RHI。

**被否**
- 一开始就 `wid`：无法 UI 叠加，UX 退化；
- 自研 HDR 合成器：2000+ 行，超出 v0.1 范围；
- 只用 Flutter：Windows 两条路都走不通。

---

## ADR-008 · 状态单向流动，禁止 UI 轮询

**背景**
mpv 属性变化频繁，双向绑定会导致状态回环。

**决策**
- 后端 → `PlayerStatus` 值拷贝 → Qt 信号 → QML 绑定；
- 命令立即返回，UI 乐观更新，回传状态再校正；
- 位置更新节流 100ms。

**后果**
- 单一真相；
- 需要去重（`revision`）；
- 拖进度条时 UI 与真实位置短暂不一致（可接受）。

**被否**
QML 属性双向绑定到 mpv 属性、UI 定时轮询 `status()`。

---

## ADR-013 · Windows 视频改为原生窗口 + HDR 直通

**背景**
v0.1 原计划使用 libmpv render API → Qt FBO（SDR）。实际验证发现：
FBO 是 8bit sRGB，无法输出 HDR；而 HDR 是产品的硬需求。

**决策**
Windows 主路径改为 **`--wid` 子窗口**：
- `MpvNativeVideoItem` 创建 `WS_CHILD | WS_EX_TRANSPARENT` 子窗口；
- mpv 用 `gpu-next + d3d11` 自建 10bit 交换链；
- `target-colorspace-hint=yes` 输出 PQ/BT.2020；
- 鼠标事件穿透给 Qt，输入/菜单/侧栏不受影响。

FBO 路径保留给非 Windows 与回退场景。

**后果**
- 实测 `VO: d3d11[p010]`、`vo colorspace: pq|bt.2020`、`outHdr hdr10`；
- 视频不再属于 Qt 场景，截图工具需抓屏；
- 全屏时控制条显示会压缩视频区域（避免子窗口遮挡）。

**被否**
- 继续 FBO：无法 HDR；
- 自绘 HDR 合成器：工作量过大；
- Qt 10bit 交换链：Qt 6.8 不提供。

---

## ADR-014 · 现代深色 MPC-HC 界面

**背景**
经典浅色皮肤与目标用户预期不符；参考图为现代深色 MPC-HC：
无顶部菜单栏、无底部状态栏、细进度条 + 图标工具栏、右侧面板。

**决策**
- 深色主题（`#141414 / #1E1E1E / #E8E8E8 / #4DA3FF`）；
- 移除菜单栏与状态栏；命令进右键菜单与工具栏；
- 自绘单色 SVG 图标（`qrc:/icons`）；
- 增加 `SidePanel` 容器（可扩展）；
- 保留 Qt Quick Controls Basic 作为控件底座，**不引入第三方 UI 库**。

**后果**
- 界面更接近现代播放器；
- 菜单/弹窗必须用 `Popup.Window` 才能覆盖原生视频；
- 左键单击播放/暂停、双击全屏（单击延迟 300ms 区分）。

**被否**
- 第三方 UI 库（Qaterial/FluentUI）：增加依赖，且原生视频窗口的 z-order 仍需自行处理；
- 保留菜单栏：与参考设计冲突。

---

## ADR-015 · 画面滤镜走 libplacebo

**背景**
需要 madVR 类画质选项（锐化、去色带、缩放算法、色调映射等）。

**决策**
直接映射到 mpv / libplacebo 属性：
`scale`、`dscale`、`cscale`、`scale-antiring`、`sharpen`、`deband`、
`correct-downscaling`、`sigmoid-upscaling`、`tone-mapping`、`dither`、
`interpolation`、`gamma/contrast/brightness/saturation`。

通过 `IPlayerBackend::setVideoOption` 统一应用：
初始化前用 `mpv_set_option_string`，运行时用 `mpv_set_property_string`。

**后果**
- 设置页与右键菜单可即时调整；
- 无神经网络类算法（不是 madVR 的逐算法复刻）；
- 参数持久化到 QSettings。

**被否**
- 接入 VapourSynth 滤镜链：依赖重、跨平台难；
- 自写 shader：维护成本高。

---

## ADR-016 · 无系统窗口外壳 + 高分屏

**背景**
参考设计没有系统标题栏；同时需要支持 125%–200% 缩放与多显示器不同 DPI。

**决策**
- `Qt.FramelessWindowHint`，自绘标题栏与窗口按钮；
- 拖动用 `startSystemMove()`，缩放用 `startSystemResize()`（OS 原生行为，兼容 DPI）；
- 最大化按 `QScreen::availableGeometry / devicePixelRatio` 计算工作区；
- 内嵌 manifest 声明 `PerMonitorV2`，Qt 使用 `PassThrough` 分数缩放；
- 原生视频子窗口按 `effectiveDevicePixelRatio` 换算物理像素；
- 窗口尺寸以逻辑像素持久化，启动时限制在工作区并居中。

**后果**
- 无系统标题栏/阴影/Alt+Space 系统菜单；
- 最大化不覆盖任务栏；
- 在 1.875× / 3.0× 等分数缩放下视频与 UI 对齐（已实测）；
- 多显示器不同 DPI 下，工作区计算以当前屏幕 DPR 为准。

**被否**
- 保留系统标题栏：与参考设计冲突；
- 用 `showMaximized()`：无边框窗口可能覆盖任务栏，且在部分环境阻塞；
- 手动拖动（改 x/y）：跨 DPI 时抖动，且失去系统贴边行为。

---

## ADR-017 · 组件级输入作用域（InputScope）

**背景**
窗口级事件过滤器把所有鼠标按下都派发到全局 ActionMap，导致：
- 左键在任意位置都切换播放/暂停，按钮/滑块/标题栏点击被吞掉；
- 右键在工具栏、标题栏、侧栏也会弹出视频菜单；
- 单击的延迟与双击识别被绕开，出现重复触发。

**决策**
引入组件级 `InputScope`：
- 每个组件声明 `capturesPointer` / `capturesKeys` / `bindings` /
  `propagateUnhandled`；
- 指针按下取场景坐标下最上层的作用域；
- 作用域命中绑定则发 `triggered(action, trigger, pos)`；
- 未命中且 `propagateUnhandled=false` 时消费但不冒泡；
- `capturesPointer=false` 或未命中任何作用域 → 交还给 QML 控件；
- 全局 ActionMap 只保留键盘与手柄；
- 视频区的指针绑定从全局表移入 `InputScope(scopeId="video")`；
- `captureTriggers` 允许容器只接管部分触发（如仅右键/滚轮），左键仍交给子控件；
- 标题栏/工具栏/进度条/侧面板保留空作用域作为后续绑定槽位。

**后果**
- 左键恢复：按钮、滑块、窗口控件、标题栏都能正常点击；
- 右键菜单只在视频区触发；
- 单击延迟、双击、长按都在作用域内完成，不会重复触发；
- 增加组件专属行为只需改该组件的 `bindings`。

**被否**
- 继续用全局 ActionMap 派发指针：无法区分组件；
- 用一个全局 `videoRect` 做坐标判断：容器/子控件仍然互相抢事件；
- 每个组件自己写事件过滤器：重复且难以统一手势。

---

## ADR-018 · 鼠标手势阈值使用系统双击间隔

**背景**
固定 300ms 的双击窗口短于 Windows 的系统双击间隔，慢速双击会被拆成
两次单击（先暂停、再全屏）。

**决策**
- 识别器对鼠标使用 `QStyleHints::mouseDoubleClickInterval() + 60ms`；
- 触摸/笔保持 300ms；
- 右键打开菜单时取消尚未派发的单击。

**后果**
- 鼠标双击不会再触发一次暂停；
- 单击播放/暂停有约 0.5s 延迟（与系统双击间隔一致），这是
  “单击 + 双击”共存必须付出的代价；
- 触摸保持更低延迟。

---

## ADR-009 · 纯 QML，不使用 QWidget

**背景**
QWidget 与 QML 混用会带来两套渲染/焦点/输入模型。

**决策**
应用窗口只用 `QQuickWindow`/`QQuickView`；不使用 `QWidget`、`QQuickWidget`。

**后果**
- 单一事件路径；
- 无法复用 QWidget 生态组件；
- 嵌入原生窗口时需用 `QWindow::fromWinId` + 几何同步（v1.0）。

**被否**
QWidget 主窗口 + QML 局部：两套焦点与 DPI 处理。

---

## ADR-010 · 不自绘 UI，不用 ImGui/Dear ImGui

**背景**
自绘 UI 在视频播放器里很常见（OSD、调试面板）。

**决策**
除视频画面与进度条自绘外，所有控件使用 Qt Quick 标准控件。

**后果**
- 无障碍、IME、焦点、剪贴板全部可用；
- 视觉受 Qt 控件能力限制（可通过 style 扩展）。

**被否**
ImGui 自绘：无无障碍、无 IME 候选窗，违背核心命题。

---

## ADR-011 · `cpap_core` 不依赖 Qt

**背景**
需要给核心逻辑写不依赖 GUI 的单元测试，并为未来其他前端留出可能。

**决策**
`src/core` 只依赖 C++ 标准库；Qt 类型只出现在 `src/player`、`src/input`、`src/backend`、`src/ui`。

**后果**
- 核心可独立测试；
- 需要在边界做 `std::string` ↔ `QString` 转换；
- CI 强制检查 `src/core` 不含 `#include <Q...>`。

**被否**
核心直接用 Qt：测试需要 QApplication，且绑定框架生命周期。

---

## ADR-012 · UI 采用 MPC-HC 经典外观

**背景**
产品需要一个成熟、密度高、桌面用户熟悉的播放器界面。此前的深色现代主题与“播放器工具”的定位不符。

**决策**
界面外观对齐 **Media Player Classic - Home Cinema**：
- 浅色经典 Windows 控件（`#F0F0F0` 底、黑字、`#316AC5` 选中）；
- 顶部菜单栏 + 底部控制条 + 状态栏；
- 视频右键完整层级菜单；
- 选项为“左侧分类 + 右侧分组框 + 确定/取消/应用”的模态窗口。

**后果**
- 几乎无动效、无圆角、无阴影；
- 图标使用几何字符而非彩色 emoji；
- 触摸设备仅放大按钮尺寸（44dp），不改变视觉风格；
- 外观仍是纯 QML，业务层无感知。

**被否**
| 方案 | 原因 |
|---|---|
| 现代深色主题 | 与目标用户习惯不符 |
| 自绘图标集 | 增加资源与跨平台字体风险 |
| 移动端独立视觉 | 破坏“同一套交互”原则 |

---

## ADR-019 · Android 首版使用 NullPlayer 验证交互面

**背景**
libmpv 在 Android 上需要 NDK 交叉编译 mpv/FFmpeg/libplacebo，并接入
`SurfaceView`/`ANativeWindow`/AAudio/HDR dataspace，周期长、风险集中。
而交互面（QML、InputScope、IME、生命周期）与视频后端无关，可以先独立验证。

**决策**
- 首版 Android 固定 `CPAP_WITH_MPV=OFF`，使用 `NullPlayer` + `NullVideoPresenter`；
- 平台差异只通过平台类 `cpap::Platform` 暴露能力（当时名为 `platform_capabilities`，
  见 ADR-019）：
  `windowChromeAvailable=false` 隐藏自绘标题栏/窗口按钮/缩放边缘；
- 窄屏自动降级：工具栏 `compact`、侧栏宽度 `min(320, 75%)`、手机首屏关闭侧栏；
- 新增 `android/AndroidManifest.xml`（应用名、视频/音频 VIEW intent）；
- 工具链全部命令行：JDK 17 zip + cmdline-tools + NDK + Gradle + Qt Android kit；
- `scripts/bootstrap-android.ps1` 安装，`scripts/build-android.ps1` 构建 Debug APK。

**后果**
- 在真实设备/虚拟机上先验证 UI、输入作用域、IME、返回键、旋转与生命周期；
- APK 体积约 22 MB（Qt 运行时），不含 mpv；
- 视频区域首版为空态，播放控制按钮不会崩溃，但看不到画面；
- 下一阶段再接 libmpv，替换 Presenter，不动交互层。

**后续**
见 ADR-020：libmpv 已接入，Android 现在通过 GLES FBO 输出真实画面。

**被否**
| 方案 | 原因 |
|---|---|
| 先交叉编译 libmpv 再做 UI 验证 | 反馈周期长，输入/IME 问题会被视频问题掩盖 |
| 安装 Android Studio | 用户不需要 IDE；命令行工具链足够 |
| 为 Android 单独写一套 QML | 违反“交互面一致” |

---

## ADR-020 · Android 视频输出先用 libmpv render API + GLES FBO

**背景**
Windows 的 `--wid` + D3D11 路径依赖原生子窗口与交换链，Android 不能用。
Android 的零拷贝路径需要 `SurfaceView`/`ANativeWindow`，并涉及 Java 层与生命周期，
周期较长；而 libmpv 已提供 OpenGL(ES) render API。

**决策**
- Android 使用 `vo=libmpv` + `gpu-api=opengl` + `MPV_RENDER_API_TYPE_OPENGL`；
- 渲染目标为 `QQuickFramebufferObject`，由 Qt 场景合成；
- FBO 尺寸按 `effectiveDevicePixelRatio()` 换算为物理像素；
- `MpvVideoItem::setSource()` 负责初始化 mpv（render API 模式）；
- 使用 mpv-android 预编译 `libmpv.so`，并随 APK 打包其 `libc++_shared.so`；
- 音频保持默认，audiotrack 失败时由 mpv 回退到 AAudio。

**后果**
- 在 Android 12 虚拟机上已验证真实解码与画面输出
  （`VO: [libmpv] 1280x720`、`AO: [aaudio]`、`mediacodec-copy`）；
- 输出为 SDR、8bit，经过一次 GPU 拷贝；HDR 与零拷贝硬解仍未实现；
- 后续可替换 Presenter 为 SurfaceView，不影响 QML/输入层。

**被否**
| 方案 | 原因 |
|---|---|
| 首版直接上 SurfaceView + 零拷贝 | 需要 JNI 生命周期/旋转/尺寸处理，无法先验证渲染管线 |
| 自研 Vulkan 后处理 | 成本高；libplacebo 已覆盖滤镜，先解决输出路径 |
| 继续 NullPlayer | 无法验证平台视频输出 |

---

## ADR-021 · Vulkan 作为跨平台效果面后端

**背景**
效果面已经统一到 mpv `gpu-next` + libplacebo，但 Windows 走 D3D11、Android 走 GLES。
两套后端在 shader 精度、滤镜可用性、性能上存在差异，也增加验证成本。
Vulkan 是 libplacebo 的一等后端，可以统一三平台的着色器与后处理行为。

**决策**
- 效果面目标后端统一为 **Vulkan**（`gpu-api=vulkan` + 平台 `gpu-context`）；
- Windows：`gpu-context=winvk` + `--wid`(HWND)，已验证 HDR10 直通；
- Linux：`x11vk` / `waylandvk`；
- Android：`androidvk` + `--wid`(SurfaceView 的 Surface)；
- 后端通过 `--gpu vulkan|d3d11` 选择，默认暂保留 D3D11，Android 可用后切换默认；
- 滤镜参数（scale/sharpen/deband/tone-mapping…）与后端解耦。

**后果**
- Windows 上 Vulkan 与 D3D11 均输出 `pq|bt.2020` / `hdr10`，硬解分别为
  `nvdec` 与 `d3d11va`；
- Android 官方预编译 mpv-android 没有 `androidvk`；已用 mpv-android PR #596
  自建 libmpv **v0.41.0**（`vulkan >= 1.3.238`），NDK r29 + shaderc；
- 在 MuMu（Android 12 / 15，翻译层 GPU）上 `gpu-context=androidvk` 已跑通：
  SDR/HDR10 输出（`yuv420p10`、`outHdr hdr10`）均正常；
- 同一实例上 GLES 路径可 `mediacodec` 零拷贝；Vulkan 路径因
  AHardwareBuffer 交错失败（`GraphicBuffer(4x4) failed`）回退软解，
  真机需复测 Vulkan + MediaCodec 交错；
- 中低端设备可能只有 Vulkan 1.2，需要运行时检测并回退 GLES；
- 在不支持 HDR 的显示设备上，HDR 直通会呈现发灰/发白，这是预期现象。

**被否**
| 方案 | 原因 |
|---|---|
| 继续各平台各写一套后端 | 行为/性能不可比，验证成本高 |
| 自研 Vulkan 渲染器 | 解码、色彩管理、HDR 元数据全部要自己做 |
| 只依赖 GLES | 无法满足“跨平台一致”和 HDR 输出目标 |


## ADR-022 · 移除 libmpv 后端，NativePipeline 成为唯一后端

> 日期：2026-12-06　｜　状态：已实施　｜　取代 ADR-006 / ADR-007 / ADR-020 / ADR-021 的后端结论

**背景**
S1–S3 完成后，FFmpeg + libplacebo/Vulkan 已经在 Windows 上跑通软/硬解、HDR 直通、
libass 字幕叠加与 GPU 零拷贝。libmpv 后端只剩两个作用：历史参照、以及"效果面对照"。
它同时带来三项持续成本：
1. 双后端让所有 UI 改动都要验证两遍（预览缩略图、渲染 API 选项、caps 分叉）；
2. 维护 `MpvPlayer` / `MpvVideoItem` / `MpvNativeVideoItem` / `MpvPreviewThumbnailer`
   四套与 NativePipeline 语义重复的实现；
3. 依赖面多一个 430MB 的 `third_party/mpv`，以及 Android 侧需要替换 `libc++_shared.so`
   的打包特例。

**决策**
- 删除 `src/backend/mpv/**`、`IVideoPresenter` / `NullVideoPresenter`、
  `platform/android_video_surface.*`、`scripts/fetch-mpv-android.ps1` 与 `third_party/mpv`；
- 删除 `CPAP_WITH_MPV` 构建选项；`NativePipeline` 是唯一后端；
- 视频输出统一为"场景纹理"（`SinkKind::SceneTexture`）：渲染结果交给 Qt 场景图，
  浮层天然叠在画面之上，HDR 由 `QSG_RHI_HDR` 交换链负责；
- 管线契约里删掉 `EngineInternal` / `NativeSurface` 等只为引擎后端存在的枚举值；
- `--backend` 参数保留但只接受 native（其余值打警告并回落）。

**后果**
- 依赖清单变为：Qt 6 + FFmpeg + libplacebo + libass（freetype/harfbuzz/fribidi/libunibreak）+ 可选 SDL3；
- 进度条缩略图暂时失去实现（原由 `MpvPreviewThumbnailer` 提供第二路解码），
  后续用 FFmpeg 单独解码一路做原生 thumbnailer；
- 位图字幕（PGS/DVD）仍未支持，与本次移除无关；
- 效果面只剩一套算法，符合 C2「无平台分支」与"一份算法跨三平台"的原始目标。

**放弃的替代方案**
| 方案 | 原因 |
|---|---|
| 保留 libmpv 作为可选后端 | 需要长期双份验证与两套 caps 测试矩阵，收益（对照）可由基线截图替代 |
| 保留 mpv 仅作 Android 输出 | 违反"三平台同一套算法"，且 Android 侧打包特例会一直存在 |
---

## ADR-019 · 平台能力统一走 `cpap::Platform` 平台类

**背景**
C2 只规定了"业务代码里不出现平台判断宏"，但实际泄漏不止宏：
UI 层曾经直接引用 Windows 专有的 `D3d11VideoItem`；应用层直接用 `QStandardPaths` /
`QStorageInfo` 枚举系统位置；入口有 `LOCALAPPDATA`、`#ifdef Q_OS_ANDROID` 和
残留的 `android_vulkan.h` 引用（Android 构建早已断链）。这类泄漏在单一平台上不会报错，
换平台才炸，而且无法用宏检查发现。

**决策**
1. 上层（`src/ui`、`src/app`、`src/player`、`src/input`、`src/core`、`src/pipeline` 的共享部分、
   `src/remote`）**不得**直接使用系统接口或其他平台依赖接口（Win32 / DXGI / JNI / SAF /
   注册表 / 系统路径枚举 / 平台专有 QML 类型）。
2. 所有平台相关能力通过**平台类** `cpap::Platform`（`src/platform/platform.h`）调用；
   进程内唯一实例 `cpap::platform()`。
3. 每个平台一份实现：`src/platform/win32/`、`src/platform/android/`、`src/platform/linux/`，
   由 CMake 按平台选择，**共享代码零平台宏**。
4. 允许继承平台类追加平台独立方法和实现；但追加接口不得被上层直接调用 —— 平台特有能力
   必须在基类上表达成通用语义（"不支持" = 返回 false / 空），即**调用时分支屏蔽**。
5. 平台能力清单（当前）：图形环境装配、QML 类型注册、JSVM/运行时注册、窗口外壳、
   系统边框、圆角裁剪、等比缩放锁、工作区、HDR 能力、硬件解码器命名、网络路径规范化、
   可播放目标解析、常用位置/存储根/配置/日志目录、老配置迁移、系统文件选择器、
   视频输出项（零拷贝 / 回读）。

**后果**
- `scripts/check-no-platform.ps1` 从"只查平台宏"扩展为 A–E 五类规则，扫描范围加入
  `src/app`、`src/remote`；白名单只剩 `export.h`（`__declspec`）。
- `main.cpp` 不再需要平台宏白名单；Android 的 JVM 注册、alpha 缓冲、渲染后端/HDR 环境
  变量都移进平台类。
- QML 只认平台中立类型名 `Cpap.VideoOutputItem`；零拷贝/回读切换由平台实现内部完成。
- 新增平台 = 新增 `src/platform/<os>/` 一份实现 + CMake 分支，上层零改动。

**被否**
| 方案 | 原因 |
|---|---|
| 继续用自由函数（原 `platform_capabilities.h`） | 无法让平台追加实现，也无法给调用方一个"能力对象"做注入/替换（测试） |
| 上层各自 `#ifdef` 屏蔽 | 平台知识扩散，换平台要全文搜索；正是本 ADR 要消除的问题 |
| 在 QML 里判断 `app.gpuZeroCopy` 选两种视频项类型 | QML 会引用平台专有类型名，Android 上类型不存在 |
