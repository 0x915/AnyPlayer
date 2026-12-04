.pragma library

// 现代 MPC-HC 深色主题
var bg           = "#141414"
var face         = "#1E1E1E"   // 工具栏 / 面板
var faceHover    = "#2F2F2F"
var facePressed  = "#3A3A3A"
var faceSunken   = "#101010"
var panel        = "#1A1A1A"
var panelHeader  = "#202020"

var text         = "#E8E8E8"
var textDisabled = "#6E6E6E"
var textDim      = "#9A9A9A"

var accent       = "#4DA3FF"
var highlight    = "#2F6FBE"
var highlightText= "#FFFFFF"

var border       = "#333333"
var borderLight  = "#444444"
var borderDark   = "#0D0D0D"

var menuBg       = "#262626"
var videoBg      = "#000000"
var statusBg     = "#1E1E1E"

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

// 帧模式的时间：0:02:16/3（斜线后是“这一秒里的第几帧”，按取样帧率计）
function timeFrame(ms, fps) {
    if (!isFinite(ms) || ms < 0) ms = 0
    var rate = Math.max(1, Math.round(fps || 1))
    var total = Math.floor(ms / 1000)
    var h = Math.floor(total / 3600)
    var m = Math.floor((total % 3600) / 60)
    var s = total % 60
    var pad2 = function (v) { return (v < 10 ? "0" : "") + v }
    var base = h > 0 ? h + ":" + pad2(m) + ":" + pad2(s) : pad2(m) + ":" + pad2(s)
    var frame = Math.round((ms % 1000) * rate / 1000)
    if (frame >= rate) frame = rate - 1
    return base + "/" + pad2(frame)
}
