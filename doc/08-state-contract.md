# 08 · 状态契约

> 交互面与效果面的唯一通道。两边都不允许泄漏对方的类型。

## 1. 契约总览

```
┌─────────────┐    PlayerCommand（方法调用）   ┌──────────────┐
│ 交互面       │ ────────────────────────────→ │ 效果面        │
│ PlayerService│                              │ IPlayerBackend│
│             │ ←──────────────────────────── │              │
└─────────────┘    PlayerStatus（值拷贝）       └──────────────┘
```

| 方向 | 类型 | 规则 |
|---|---|---|
| 下行 | 方法调用（`open/pause/seek/...`） | 立即返回，不阻塞；失败通过状态上报 |
| 上行 | `PlayerStatus` 值拷贝 | 只在字段变化时上报；线程固定 |

## 2. 数据结构

```cpp
enum class PlaybackState { Idle, Opening, Buffering, Playing, Paused, Ended, Error };
enum class HdrKind       { Unknown, Sdr, Hdr10, Hdr10Plus, DolbyVision };
enum class ErrorCode     { None, FileNotFound, UnsupportedFormat, DecoderUnavailable,
                           AudioUnavailable, Network, Internal };

struct MediaInfo {
    std::string title;
    int64_t durationMs = 0;
    int     width = 0, height = 0;
    double  fps = 0.0;
    HdrKind sourceHdr = HdrKind::Unknown;
    std::string videoCodec, audioCodec;
    int     audioChannels = 0, audioSampleRate = 0;
    bool    hasVideo = false, hasAudio = false;
};

struct PlayerStatus {
    PlaybackState state      = PlaybackState::Idle;
    int64_t positionMs       = 0;
    int64_t durationMs       = 0;
    float   volume           = 100.0f;     // 0..100
    bool    muted            = false;
    double  speed            = 1.0;
    bool    seekable         = false;
    bool    buffering        = false;
    bool    hwdecActive      = false;
    HdrKind outputHdr        = HdrKind::Sdr;
    MediaInfo media{};

    int     audioTrackId     = -1;
    int     subtitleTrackId  = -1;
    bool    subtitleVisible  = false;
    int     audioTrackCount  = 0;
    int     subtitleTrackCount = 0;

    ErrorCode   error        = ErrorCode::None;
    std::string errorDetail;               // 仅日志，UI 不直接展示
    uint64_t    revision     = 0;          // 单调递增，用于去重
};
```

**约束：**
- 不含 `void*`、`HWND`、`jobject`、`QString`。
- 字符串用 UTF-8 `std::string`。
- 所有字段可默认构造（便于测试）。

## 3. 后端接口

```cpp
class IStatusSink {
public:
    virtual ~IStatusSink() = default;
    /// 在 backend 的属主线程（UI 线程）回调。必须允许重入 setXxx 吗？不允许。
    virtual void onStatus(const PlayerStatus& s) = 0;
};

class IPlayerBackend {
public:
    virtual ~IPlayerBackend() = default;

    virtual void setStatusSink(IStatusSink* sink) = 0;

    virtual bool open(std::string_view url, std::string* error) = 0;
    virtual void close() = 0;

    virtual void setPaused(bool paused) = 0;
    virtual void stop() = 0;
    virtual void seekTo(int64_t ms) = 0;
    virtual void seekBy(int64_t deltaMs) = 0;

    virtual void setVolume(float v) = 0;       // 0..100
    virtual void setMuted(bool) = 0;
    virtual void setSpeed(double) = 0;

    virtual void selectAudioTrack(int id) = 0;
    virtual void selectSubtitleTrack(int id) = 0;
    virtual void setSubtitleVisible(bool) = 0;

    virtual PlayerStatus status() const = 0;
};
```

| 规则 | 说明 |
|---|---|
| S1 | 所有方法在 **UI 线程**调用 |
| S2 | 方法不得阻塞超过 1ms；耗时操作交给后端内部线程 |
| S3 | `onStatus` 只在 UI 线程回调 |
| S4 | `onStatus` 可能高频（位置更新 4–10Hz），**不得**在回调里做重活 |
| S5 | `open` 失败返回 `false` 并填 `error`，同时上报 `state = Error` |

## 4. Qt 门面：PlayerService

```cpp
class PlayerService : public QObject {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY statusChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY statusChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY statusChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY statusChanged)
    Q_PROPERTY(QString title READ title NOTIFY statusChanged)
    Q_PROPERTY(bool hwdecActive READ hwdecActive NOTIFY statusChanged)
    Q_PROPERTY(QString outputHdr READ outputHdr NOTIFY statusChanged)
public slots:
    void open(const QUrl& url);
    void togglePause();
    void stop();
    void seekBy(qint64 ms);
    void seekTo(qint64 ms);
    void setSpeed(double s);
    void cycleAudioTrack();
    void cycleSubtitleTrack();
    void toggleSubtitle();
signals:
    void statusChanged();
    void positionChanged();
    void errorOccurred(int code, const QString& message);
};
```

**去重规则：** 位置每 100ms 最多发一次；其他字段变化立即发。
**UI 只读 `PlayerService`，禁止直接持有 `IPlayerBackend`。**

## 5. 状态机

```
Idle ──open()──→ Opening ──首帧──→ Playing ⇄ Paused
                     │                  │
                   失败                 └─stop()──→ Idle
                     ↓
                   Error ──open()──→ Opening

Playing ──EOF──→ Ended ──seek/重播──→ Playing
Playing ──缓冲不足──→ Buffering ──恢复──→ Playing
```

| 迁移 | 触发 | UI |
|---|---|---|
| `Idle → Opening` | `open` | 加载指示 |
| `Opening → Playing` | 首帧 | 淡入 |
| `Opening → Error` | 解码失败/文件不存在 | 错误页 |
| `Playing → Buffering` | 缓存耗尽 | 角标 |
| `Playing → Ended` | EOF | 重播按钮 |
| 任意 `→ Idle` | `close` | 首页 |

## 6. 时间与时钟

| 项 | 规则 |
|---|---|
| `positionMs` | 由 mpv 的 `time-pos` 提供，UI 不做插值 |
| 进度条拖动 | UI 显示本地位置，松手后 `seekTo`，以回传状态为准 |
| 单调时钟 | 仅用于手势/节流，不用于播放时间 |
| 大跳转 | `seekTo` 不带 `absolute+exact`，允许关键帧对齐 |

## 7. 错误处理

| 码 | 触发 | UI 文案（中文） | 可恢复 |
|---|---|---|---|
| `FileNotFound` | 打开失败 | 文件不存在或无法访问 | 否 |
| `UnsupportedFormat` | 无解码器 | 不支持该格式 | 否 |
| `DecoderUnavailable` | 硬解失败且软解不可用 | 无法解码该视频 | 否 |
| `AudioUnavailable` | 音频设备失败 | 音频设备不可用，已静音播放 | 是 |
| `Network` | 网络源失败 | 网络错误 | 是 |
| `Internal` | 其他 | 播放失败 | 视情况 |

**规则：** `errorDetail` 只写日志，不直接展示给用户（可能含路径、URL 隐私）。

## 8. 线程与重入

```
[mpv 线程] 属性变化
   → wakeup(notify)
      → QMetaObject::invokeMethod(playerService, ..., QueuedConnection)   // 唯一跨线程点
         → [UI 线程] 读取属性 → 组装 PlayerStatus → 去重 → emit
```

| 禁止 | 原因 |
|---|---|
| 在 wakeup 回调中调用 `mpv_get_property` | 死锁 |
| 在 `onStatus` 中再调用后端方法 | 重入 |
| 从渲染线程调用 `PlayerService` | 线程不安全 |
| UI 直接读 `status()` 轮询 | 浪费 CPU，破坏单向流 |

## 9. 测试

| 用例 | 期望 |
|---|---|
| `open` 不存在的文件 | `state=Error, error=FileNotFound`，且只上报一次 |
| 连续 `setVolume` 10 次 | 状态合并，UI 只收到最终值（≥1 次） |
| `seekTo(-100)` | 钳制到 0 |
| `seekTo(duration+1000)` | 钳制到 duration |
| `speed=0` | 钳制到 0.25 |
| 播放结束 | `state=Ended`，位置等于 duration |
| 关闭再打开 | `revision` 递增，无残留轨道信息 |
