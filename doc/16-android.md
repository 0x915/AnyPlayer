# 16 · Android 首版

> 目标：**不安装 Android Studio**，用命令行工具链构建并验证“交互面”与“视频渲染管线”。
> HDR / 硬解直通留到真机验证。

> **状态更新（移除 libmpv 后）**：Android 与 Windows 现在共用同一套 `NativePipeline`
> （FFmpeg 解码 + libplacebo/Vulkan 渲染，结果作为 QML 场景图纹理）。本文档中
> `--wid` / GLES FBO / 预编译 libmpv 等章节保留为**历史记录**，代码与脚本已删除；
> 新的 Android 渲染路径见 [17 · 管线架构](17-pipeline-architecture.md) §9（平台垫片）
> 与 `src/pipeline/platform/android/`。

## 1. 当前状态

| 能力 | 状态 | 说明 |
|---|---|---|
| APK 构建 / 安装 / 启动 | ✅ | Debug APK，调试签名，可直接 `adb install` |
| QML 界面与窄屏布局 | ✅ | 手机竖屏自动 compact，侧栏默认收起；默认启用内嵌 UI 模式 |
| 组件级输入作用域 | ✅ | 触摸单击/长按、返回键已验证 |
| 内嵌面板模式 | ✅ | 手机竖屏：无侧板栏/浮动窗口，选项为全屏分类列表 + 单页 |
| 平板布局 | ⚠️ | 右侧停靠设置面板 + 播放列表侧板栏（已用桌面 900×700 模拟验证） |
| 文本输入 / IME | ✅ | 输入框、软键盘连接、回车提交 |
| 音频输出 | ⏳ | `pipeline/platform/android/`（AAudio）待真机验证 |
| 硬件解码 | ⏳ | MediaCodec → `AHardwareBuffer` 垫片待真机验证 |
| HDR10 直通 | ⏳ | 与 Windows 同一条色彩管线（scRGB/PQ），待真机复测 |
| 渲染 API | ⏳ | 与 Windows 同一套 libplacebo/Vulkan 算法（不再有 GLES/`--wid` 分支） |

> 平台相关实现集中在平台类：`src/platform/android/`（JNI / JVM 注册、content:// 解析、
> SAF 选择器、alpha 缓冲、QML `VideoOutputItem`），上层不出现任何 Android 专有代码
> （ADR-019）。§3 里的 `SurfaceView` / `--android-vk` 等是 mpv 时代的历史记录。

## 2. 工具链（全部 zip，无安装器）

| 组件 | 版本 | 位置 |
|---|---|---|
| JDK | Temurin 17 | `D:\Tools\Android\jdk17` |
| Android SDK | platform-tools / platforms;android-35 / build-tools;35.0.0 | `D:\Tools\Android\sdk` |
| NDK | 26.1.10909125 | `D:\Tools\Android\sdk\ndk\26.1.10909125` |
| Gradle | 8.9 + wrapper 8.10（腾讯镜像） | `D:\Tools\Android\gradle-8.9` |
| Qt Android | 6.8.3 `android_x86_64` | `D:\Tools\Qt\6.8.3\android_x86_64` |
| Qt Host | 6.8.3 `msvc2022_64` | `D:\Tools\Qt\6.8.3\msvc2022_64` |
| 依赖 | `third_party/deps`（FFmpeg / libplacebo / libass，Windows 侧构建产物） | 交叉编译流程待补 |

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

Android 有两条路径：

### 3.1 回退：libmpv render API + GLES FBO（`--fbo`）〔历史，已删除〕

```
libmpv（vo=libmpv, gpu-api=opengl）
  → MPV_RENDER_API_TYPE_OPENGL
  → QQuickFramebufferObject 的 FBO
  → Qt Quick 场景（GLES）
```

产物：`VO: [libmpv] 1280x720`，硬解 `mediacodec-copy`，UI 可叠加。
只有在 Surface 创建失败或显式 `--fbo` 时使用。

### 3.2 默认：SurfaceView + `--wid`（零拷贝 / HDR / Vulkan）〔历史，已删除〕

```
SurfaceView(Surface) → mpv --wid
  → gpu-context=android（GLES）或 androidvk（Vulkan）
  → 直接渲染到 Surface，hwdec=mediacodec 零拷贝
```

Android 默认走这条路；不需要额外参数：

```powershell
adb shell am start -n org.cpap.anyplayer/org.qtproject.qt.android.bindings.QtActivity \
  --es applicationArguments "/data/user/0/org.cpap.anyplayer/files/sample.mp4"
```

后端选择：

| 参数 | 行为 |
|---|---|
| 无 | 有 Vulkan 设备时用 `androidvk`，否则 GLES |
| `--android-vk:<path>` | 强制 Vulkan |
| `--android-gles:<path>` | 强制 GLES（零拷贝 `mediacodec`） |
| `--fbo:<path>` | 回退到 QML FBO 路径（`mediacodec-copy`） |

**合成方式**（视频在下、QML 控件在上）：

1. 视频 `SurfaceView` 以普通层级加入 `android.R.id.content` 的最底层；
2. 找到 Qt 的 `QtSurface`，调用 `setZOrderMediaOverlay(true)` 并设为
   `RGBA_8888`，让 QML 层位于视频之上且保留 alpha；
3. `QQuickWindow::setDefaultAlphaBuffer(true)`，QML 窗口与视频区背景设为透明；
4. 工具栏/进度条/侧栏仍是普通 QML，可正常点击；
5. 窗口尺寸/旋转变化时，QML 调 `updateNativeSurfaceSize()`，
   mpv 收到新的 `android-surface-size`。

窗口旋转已验证：`2560x1600 → 1600x2560`，mpv 收到并重建 surface 尺寸。

已验证（MuMu Android 12 / 15，Adreno 740 翻译层）：

| 项 | GLES（默认） | Vulkan（`--android-vk`） |
|---|---|---|
| Surface 创建 | 2560×1600 | 2560×1600 |
| GPU 上下文 | `android` | `androidvk` ✅ |
| VO | `[gpu-next] 1280x720 mediacodec` | `[gpu-next] 1280x720 yuv420p10` |
| 硬解 | `mediacodec`（零拷贝） | `no`（AHardwareBuffer 交错失败，回退软解） |
| HDR10 | `yuv420p10` + `outHdr hdr10` | `yuv420p10` + `outHdr hdr10` ✅ |
| 音频 | `audiotrack` | `audiotrack` |

Vulkan HDR 日志（Android 15）：

```
[cpap] mpv GPU backend: vulkan (androidvk)
[cpap] hwdec "no"
[mpv/info] VO: [gpu-next] 1280x720 yuv420p10
[cpap] pos 1000 ms hwdec false video 1280 x 720 srcHdr hdr10 outHdr hdr10
```

> Android 15 实例上 Vulkan 解码路径会尝试 AHardwareBuffer 交错，
> 但翻译层返回 `GraphicBuffer(w=4,h=4) failed`，mpv 自动回退软解；
> 同一实例的 GLES 路径仍然是 `mediacodec` 零拷贝。真机上需重新验证
> Vulkan + MediaCodec 交错（mpv 的 AImageReader 路径）。

要点：

1. `MpvVideoItem::setSource()` 必须先 `initializeRenderApi()`，再创建渲染上下文；
2. FBO 尺寸是**物理像素**，`synchronize()` 用 `effectiveDevicePixelRatio()` 换算；
3. Surface 模式必须在启动时把 JavaVM 交给 FFmpeg（`av_jni_set_java_vm`），
   否则 MediaCodec/audiotrack 会报 “No Java virtual machine”；
4. `--android-surface` 目前是验证模式：SurfaceView 位于 Qt 之上，QML 控件被遮挡。

### 3.3 SAF / content:// URI

系统文件选择器返回的是 `content://` URI，libmpv 不认识该 scheme。
`AppController::openUrl` 会通过 `ContentResolver.openFileDescriptor()` 拿到 fd，
把 `/proc/self/fd/N` 交给 mpv，并保持 fd 到下一次打开/退出。

```
[cpap] open "content://media/external/video/media/32" -> "/proc/self/fd/115"
[mpv/info] VO: [gpu-next] 1920x1080 yuv420p
```

注意：
- SAF 的临时授权只在选择后的会话有效；重启应用后直接恢复 content URI 会失败；
- MediaStore URI（`content://media/...`）需要 `READ_MEDIA_VIDEO`（已声明）；
- fd 方案避免把 GB 级视频复制到缓存目录。

## 4. 预编译 libmpv 的注意点〔历史，已删除〕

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

### 7.1 Vulkan 路线〔历史：现已由 libplacebo/Vulkan 统一实现〕

mpv 上游已提供 `gpu-context=androidvk`（`VK_KHR_android_surface`），官方
mpv-android 预编译**没有**编译该后端，因此需要自建 libmpv。已验证的构建方式：

```bash
# Ubuntu 22.04 / 4 核 / 8 GB
apt-get install -y build-essential git cmake ninja-build pkg-config \
    nasm python3-pip openjdk-17-jdk-headless
python3 -m pip install 'meson>=1.6.1'      # Ubuntu 自带 0.61 太旧

git clone https://github.com/mpv-android/mpv-android
cd mpv-android && git fetch origin pull/596/head:pr596 && git checkout pr596
cd buildscripts && ./download.sh           # SDK + NDK r29 + 依赖源码

# 关键：mpv master 已要求 Vulkan >= 1.4.309，而 NDK r29 是 1.3.275
git -C deps/mpv fetch --depth 1 origin tag v0.41.0
git -C deps/mpv checkout v0.41.0           # 要求 >= 1.3.238，且含 androidvk
rm -rf deps/mpv/_build-x64 deps/*/_build-x64   # 换过 meson 版本必须清缓存

./buildall.sh --arch x86_64 mpv
# 产物：prefix/x86_64/lib/libmpv.so（NEEDED 含 libvulkan.so）
```

产物打包：

```bash
prefix/x86_64/lib/{libmpv,libav*,libsw*}.so
sdk/android-ndk-r29/.../x86_64-linux-android/libc++_shared.so
prefix/x86_64/include/mpv/*.h
```

放到 `third_party/mpv/android/x86_64/lib` 与 `.../include/mpv` 后重新构建 APK；
`scripts/build-android.ps1` 仍会在 gradle 打包前替换 `libc++_shared.so`。

注意：

- Vulkan 渲染**不支持**零拷贝 MediaCodec（HW+），只能 `mediacodec-copy` 或软解；
- 中低端设备可能只有 Vulkan 1.2，需要运行时检测并回退 GLES；
- MuMu 的 GPU 是翻译层，Vulkan 结果仅用于功能验证，不代表真机性能。
