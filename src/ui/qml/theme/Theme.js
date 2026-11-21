.pragma library

// 设计令牌（doc/09 §3）。所有尺寸单位：dp（Qt 的逻辑像素）。
var bg          = "#101114"
var surface     = "#1A1C21"
var surfaceHigh = "#24272E"
var text        = "#F2F3F5"
var textDim     = "#9AA0A6"
var accent      = "#4DA3FF"
var focus       = "#4DA3FF"
var danger      = "#FF5C5C"

var radiusS = 6
var radiusM = 10
var radiusL = 16

var spacingXS = 4
var spacingS  = 8
var spacingM  = 16
var spacingL  = 24

var fontS  = 12
var fontM  = 14
var fontL  = 20
var fontXL = 28

var durationFast = 120
var durationMed  = 200

function hitMin(hasTouch) {
    return hasTouch ? 48 : 32
}

function formatTime(ms) {
    if (!isFinite(ms) || ms < 0) ms = 0
    var total = Math.floor(ms / 1000)
    var h = Math.floor(total / 3600)
    var m = Math.floor((total % 3600) / 60)
    var s = total % 60
    var mm = (h > 0 && m < 10 ? "0" : "") + m
    var ss = (s < 10 ? "0" : "") + s
    return h > 0 ? h + ":" + mm + ":" + ss : mm + ":" + ss
}
