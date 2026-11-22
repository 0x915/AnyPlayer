# 16 · Android 首版

> 目标：**不安装 Android Studio**，用命令行工具链构建并验证“交互面”与“视频渲染管线”。
> HDR / 硬解直通留到真机验证。

## 1. 当前状态

| 能力 | 状态 | 说明 |
|---|---|---|
| APK 构建 / 安装 / 启动 | ✅ | Debug APK，调试签名，可直接 `adb install` |
| QML 界面与窄屏布局 | ✅ | 手机竖屏自动 compact，侧栏默认收起 |
| 组件级输入作用域 | ✅ | 触摸单击/长按、返回键已验证 |
| 文本输入 / IME | ✅ | 输入框、软键盘连接、回车提交 |
| **libmpv 播放** | ✅ | `backend=libmpv`，真实解码 1280×720 |
| **GLES 视频输出** | ✅ | `VO: [libmpv]` + `QQuickFramebufferObject`，画面铺满视频区 |
| 音频输出 | ✅ | `AO: [aaudio]`（audiotrack 因无 JVM 注册失败后回退） |
| 硬件解码 | ⚠️ | VM 上为 `mediacodec-copy`（解码后拷贝回内存），非零拷贝 |
| HDR10 直通 | ⏳ | 需要 SurfaceView + 10bit + HDR dataspace，未实现 |
| Vulkan 输出 | ⏳ | 预编译 libmpv 未包含 `androidvk`，需自建 libmpv（Vulkan + shaderc）+ SurfaceView |

## 2. 工具链（全部 zip，无安装器）

| 组件 | 版本 | 位置 |
|---|---|---|
| JDK | Temurin 17 | `D:\Tools\Android\jdk17` |
| Android SDK | platform-tools / platforms;android-35 / build-tools;35.0.0 | `D:\Tools\Android\sdk` |
| NDK | 26.1.10909125 | `D:\Tools\Android\sdk\ndk\26.1.10909125` |
| Gradle | 8.9 + wrapper 8.10（腾讯镜像） | `D:\Tools\Android\gradle-8.9` |
| Qt Android | 6.8.3 `android_x86_64` | `D:\Tools\Qt\6.8.3\android_x86_64` |
| Qt Host | 6.8.3 `msvc2022_64` | `D:\Tools\Qt\6.8.3\msvc2022_64` |
| libmpv | mpv-android `2026-09-17` 预编译 | `third_party/mpv/android` |

```powershell
# 一次性安装（含 Qt kit 与 libmpv）
pwsh .\scripts\bootstrap-android.ps1 -Abi x86_64

# 构建 APK（Debug，可直接安装）
pwsh .\scripts\build-android.ps1 -Abi x86_64

# 安装并启动
adb connect <VM_IP>:<PORT>
pwsh .\scripts\build-android.ps1 -Abi x86_64 -Install
```

> 常见 Android 虚拟机（x86_64 + ARM/GLES 翻译）使用 `android_x86_64`；
> 真机使用 `android_arm64_v8a`。

## 3. 视频渲染路径

Android 没有 `--wid` 原生窗口路径（那是 Windows 的 D3D11 方案），首版使用：

```
libmpv（vo=libmpv, gpu-api=opengl）
  → MPV_RENDER_API_TYPE_OPENGL
  → QQuickFramebufferObject 的 FBO
  → Qt Quick 场景（GLES）
```

要点：

1. `MpvVideoItem::setSource()` 必须先 `initializeRenderApi()`，再创建渲染上下文；
2. FBO 尺寸是**物理像素**，`synchronize()` 用 `effectiveDevicePixelRatio()` 换算，
   否则 mpv 只画左上角一块（已在 VM 上复现并修复）；
3. `VO: [libmpv] 1280x720 yuv420p` 表示 libmpv 已完成解码 + 色彩转换；
4. `mediacodec-copy` 仍属于硬解，但会拷贝回内存；零拷贝需要 Surface。

## 4. 预编译 libmpv 的注意点

- mpv-android 的 `libmpv.so` 依赖更新的 `libc++_shared.so`
  （`__from_chars_floating_point` 在 NDK 26 的 libc++ 中不存在）；
- `androiddeployqt` 会用 NDK 的 `libc++_shared.so` 覆盖部署目录，因此
  `scripts/build-android.ps1` 在 gradle 打包前替换为 mpv 自带版本；
- 随 APK 打包：`libmpv.so`、`libav*.so`、`libsw*.so`、`libc++_shared.so`
  （不含 mpv-android 的 `libplayer.so`）。

## 5. 虚拟机限制（重要）

| 项 | 实测 | 影响 |
|---|---|---|
| GPU | Adreno 740（**翻译层**），GLES 3.2 | 可验证画面输出，不代表真机性能 |
| 系统 | Android 12 / SDK 32 | 低于 HDR 常用路径 |
| 解码 | `mediacodec-copy` | 非零拷贝，不能验证 Surface 直通 |
| HDR | 无 10bit/HDR dataspace 证据 | **不能验证 HDR10** |

在 VM 上可以验收：libmpv 加载、GLES 输出、音画同步、旋转/尺寸变化、软件/拷贝解码。
必须在真机验收：MediaCodec 零拷贝、HDR10、10bit 交换链、4K 性能。

## 6. 已知问题

- `h264_mediacodec: No Java virtual machine has been registered`：
  audiotrack AO 需要 JVM；mpv 自动回退到 `aaudio`，音频正常；
- `after creating texture: OpenGL error INVALID_OPERATION`：
  mpv 的 GL 探测与翻译层 GLES 有差异，画面仍正常，记录待查；
- `Popup.Window` 在 Android 上会让 IME 定位错误，已改为 `Popup.Item`；
- 侧栏/菜单在窄屏可滚动，未做触屏专用布局。

## 7. 下一阶段

1. SurfaceView + `ANativeWindow`：零拷贝 `mediacodec`；
2. 10bit + HDR10 dataspace（`AVideoFrame` / `AHardwareBuffer`）；
3. 音频焦点与后台播放；
4. Android 手柄（`InputDevice`）适配。

### 7.1 Vulkan 路线（阻塞项）

mpv 上游已提供 `gpu-context=androidvk`（`VK_KHR_android_surface`），但：

- **官方预编译 mpv-android 没有编译 `androidvk`**（`libmpv.so` 中不存在该字符串）；
- 需要自建 libmpv：`-Dvulkan=enabled` + shaderc/libplacebo Vulkan，
  再配合 `--wid=<Surface>`；
- 构建脚本（mpv-android PR #596）面向 Linux/Docker，本机没有 WSL 发行版；
- 维护者确认 Vulkan 渲染 **不支持零拷贝 MediaCodec（HW+）**，
  只能 `mediacodec-copy` 或软解；
- 中低端设备可能只有 Vulkan 1.2，需运行时检测并回退 GLES。

因此 Android Vulkan 需要先解决构建环境（WSL2 Ubuntu / Linux CI），
再新增 `SurfaceView` + JNI 的 Presenter。Windows 的 Vulkan 路径已可用。
