.pragma library

// 现代 MPC-HC 深色主题
//
// HDR（scRGB 交换链）下 Qt Quick 不做 SDR 内容管理：QML 里的颜色值会被当成
// 「线性光」直接写进 FP16 缓冲，于是 #1E1E1E 这种深色会比设计值亮 9 倍，
// 整块 UI 发白发灰。开启线性 UI 时用 lin() 把 sRGB 颜色换算到 scRGB：
//   linear = sRGB_to_linear(c) * (SDR 白点 / 80)
// 系数由平台层放在 application 的动态属性 cpapHdrWhiteScale（1.0 = 不做换算）。

var _whiteScale = (function () {
    // 由 C++ 在加载 QML 之前写进引擎全局对象（.pragma library 读不到上下文属性）
    if (typeof cpapHdrWhiteScale === "number" && isFinite(cpapHdrWhiteScale)
            && cpapHdrWhiteScale > 0)
        return cpapHdrWhiteScale
    return 1.0
})()

// 是否走线性（scRGB）交换链。不能用 _whiteScale 判断：Windows 的 SDR 白点
// 恰好等于 80nits 时系数就是 1.0，但颜色依然必须做 sRGB→线性解码。
var _linearUi = (typeof cpapLinearUi === "boolean") ? cpapLinearUi : false

function _srgbToLinear(v) {
    return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
}

/// sRGB 颜色（"#RRGGBB" / "#AARRGGBB"）→ scRGB 线性颜色。
/// HDR 未启用时原样返回。超过 1.0 的分量被钳到 1.0（QColor 上限），
/// 因此接近白的颜色最多到 80nits，深/中调则是精确值。
function lin(color) {
    if (!_linearUi)
        return color
    var hex = String(color)
    var a = 1.0
    if (hex.length === 9) {
        a = parseInt(hex.substr(1, 2), 16) / 255
        hex = "#" + hex.substr(3)
    }
    if (hex.length !== 7)
        return color
    var r = parseInt(hex.substr(1, 2), 16) / 255
    var g = parseInt(hex.substr(3, 2), 16) / 255
    var b = parseInt(hex.substr(5, 2), 16) / 255
    return Qt.rgba(Math.min(1, _srgbToLinear(r) * _whiteScale),
                   Math.min(1, _srgbToLinear(g) * _whiteScale),
                   Math.min(1, _srgbToLinear(b) * _whiteScale),
                   a)
}

var bg           = lin("#141414")
var face         = lin("#1E1E1E")   // 工具栏 / 面板
var faceHover    = lin("#2F2F2F")
var facePressed  = lin("#3A3A3A")
var faceSunken   = lin("#101010")
var panel        = lin("#1A1A1A")
var panelHeader  = lin("#202020")

var text         = lin("#E8E8E8")
var textDisabled = lin("#6E6E6E")
var textDim      = lin("#9A9A9A")

var accent       = lin("#4DA3FF")
var highlight    = lin("#2F6FBE")
var highlightText= lin("#FFFFFF")

var border       = lin("#333333")
var borderLight  = lin("#444444")
var borderDark   = lin("#0D0D0D")

var menuBg       = lin("#262626")
var videoBg      = lin("#000000")
var statusBg     = lin("#1E1E1E")

var fontPx       = 12
var fontSmallPx  = 11
var titlePx      = 14

var menuHeight   = 26
var controlHeight= 30
var toolSize     = 34

function time(ms) {
    if (!isFinite(ms) || ms < 0) ms = 0
    var total = Math.floor(ms / 1000)
    var h = Math.floor(total / 3600)
    var m = Math.floor((total % 3600) / 60)
    var s = total % 60
    var mm = (h > 0 && m < 10 ? "0" : "") + m
    var ss = (s < 10 ? "0" : "") + s
    return h > 0 ? h + ":" + mm + ":" + ss : mm + ":" + ss
}

// 带毫秒的时间：0:02:16.500（小时为 0 时省略）——用于“按时间/按像素”采样的预览标签
function timeMs(ms) {
    if (!isFinite(ms) || ms < 0) ms = 0
    var total = Math.floor(ms / 1000)
    var milli = Math.floor(ms) % 1000
    var h = Math.floor(total / 3600)
    var m = Math.floor((total % 3600) / 60)
    var s = total % 60
    var pad2 = function (v) { return (v < 10 ? "0" : "") + v }
    var pad3 = function (v) { return (v < 10 ? "00" : (v < 100 ? "0" : "")) + v }
    return h > 0 ? h + ":" + pad2(m) + ":" + pad2(s) + "." + pad3(milli)
                 : pad2(m) + ":" + pad2(s) + "." + pad3(milli)
}



// 固定 HH:MM:SS.MS（小时位始终存在）——预览气泡左下角用
function timeHms(ms) {
    if (!isFinite(ms) || ms < 0) ms = 0
    var total = Math.floor(ms / 1000)
    var milli = Math.floor(ms) % 1000
    var h = Math.floor(total / 3600)
    var m = Math.floor((total % 3600) / 60)
    var s = total % 60
    var pad2 = function (v) { return (v < 10 ? "0" : "") + v }
    var pad3 = function (v) { return (v < 10 ? "00" : (v < 100 ? "0" : "")) + v }
    return pad2(h) + ":" + pad2(m) + ":" + pad2(s) + "." + pad3(milli)
}