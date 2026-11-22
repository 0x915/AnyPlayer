# 16 · Android 首版（NullPlayer）

> 目标：**不安装 Android Studio**，用命令行工具链构建并验证“交互面”在 Android 上与桌面一致。
> 效果面（libmpv / SurfaceView / AAudio / HDR）留到下一阶段。

## 1. 范围

| 本阶段做 | 本阶段不做 |
|---|---|
| APK 构建、安装、启动 | libmpv 交叉编译 |
| QML 界面在手机/平板上的布局 | 真实视频解码与渲染 |
| 组件级输入作用域（触摸/长按/滚轮） | SurfaceView / ANativeWindow |
| 文本输入与 IME | 音频焦点、后台播放 |
| 返回键、旋转、生命周期 | HDR dataspace / 10bit |

首版固定 `CPAP_WITH_MPV=OFF`，使用 `NullPlayer` + `NullVideoPresenter`。

## 2. 工具链（全部 zip，无安装器）

| 组件 | 版本 | 位置 |
|---|---|---|
| JDK | Temurin 17 | `D:\Tools\Android\jdk17` |
| Android SDK | platform-tools / platforms;android-35 / build-tools;35.0.0 | `D:\Tools\Android\sdk` |
| NDK | 26.1.10909125 | `D:\Tools\Android\sdk\ndk\26.1.10909125` |
| Gradle | 8.9 | `D:\Tools\Android\gradle-8.9` |
| Qt Android | 6.8.3 `android_x86_64` | `D:\Tools\Qt\6.8.3\android_x86_64` |
| Qt Host | 6.8.3 `msvc2022_64` | `D:\Tools\Qt\6.8.3\msvc2022_64` |

```powershell
# 一次性安装（已下载的包会跳过）
pwsh .\scripts\bootstrap-android.ps1 -Abi x86_64

# 构建 APK
pwsh .\scripts\build-android.ps1 -Abi x86_64

# 连接设备后安装并启动
adb connect <VM_IP>:<PORT>
pwsh .\scripts\build-android.ps1 -Abi x86_64 -Install
```

> 常见 Android 虚拟机（x86_64 + ARM/GLES 翻译）使用 `android_x86_64`。
> 真机使用 `android_arm64_v8a`。

## 3. 平台能力，而不是平台判断

Android 与桌面的差异集中在 `src/platform/platform_capabilities.*`：

```cpp
bool hasDesktopWindowChrome();   // Windows/Linux: true, Android: false
bool supportsNativeHdrWindow();  // Windows: true
```

QML 只读能力属性，不出现 `Qt.platform.os`：

| 能力 | 影响 |
|---|---|
| `app.windowChromeAvailable` | 隐藏自绘标题栏 / 窗口按钮 / 缩放边缘；`FramelessWindowHint` 不生效 |
| `app.nativeVideo` | 选择原生视频平面或 FBO 平面（Android 后续用 SurfaceView） |

布局在窄屏自动降级：

- 工具栏 `compact`（宽度 < 640）隐藏 30 秒跳转、音量滑块等次要项；
- 侧栏宽度 `min(320, 75% 宽)`，横屏/竖屏都不挤占画面；
- 空态提示在无窗口外壳时改为“点击下方按钮打开文件”。

## 4. 输入契约在 Android 上的映射

| 输入 | 来源 | 行为 |
|---|---|---|
| 单指点击 | `TouchBegin/Update/End` | `Primary` → 播放/暂停 |
| 双击 | 手势识别器（300ms） | `DoubleTap` → 全屏 |
| 长按 | 手势识别器 | `LongPress` → 上下文菜单 |
| 双指/滚轮 | `QWheelEvent`（触控板） | `WheelUp/Down` → 音量 |
| 返回键 | `Qt::Key_Back` | `Ui.Back` |
| 音量键 | 系统处理 | 由系统调整媒体音量 |
| 手柄 | 后续 `InputDevice` 适配 | 与桌面同一 ActionMap |

规则不变：**组件消费自己的输入，默认不向父级冒泡**；全局 ActionMap 只保留键盘/手柄。

## 5. 验收清单（首版）

1. APK 能安装、启动，无崩溃；
2. 深色 UI 在 1080×2340（约 411×891 dp）竖屏下不溢出；
3. 打开文件走系统 SAF 选择器；
4. 输入框弹出 IME，输入中文，回车提交；
5. 返回键先关闭对话框/菜单，再退出应用；
6. 旋转屏幕后布局重排，无残留尺寸；
7. 切后台再回前台，界面状态保持；
8. 空后端下播放控制不崩溃（按钮可点、状态为 0）。

## 6. 已知限制

- 没有视频渲染：`NullPlayer` 不产生媒体，视频作用域的 `capturesPointer` 为 false；
- 没有 libmpv：真实播放、HDR、音频输出需下一阶段；
- 无 Android 手柄适配：Qt 6 不再提供 `QGamepad`，需从 `InputDevice`/`KeyEvent` 自行桥接；
- 屏幕抓取与自动化：优先用 `adb shell screencap` / `adb logcat`，桌面端的 `--grab` 不适用。
