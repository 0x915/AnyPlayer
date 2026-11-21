.pragma library

// MPC-HC 风格：经典 Windows 控件配色
var face         = "#F0F0F0"
var faceHover    = "#E5F0FB"
var facePressed  = "#CCE4F7"
var faceSunken   = "#D6D6D6"

var text         = "#000000"
var textDisabled = "#6D6D6D"
var textDim      = "#4A4A4A"

var highlight    = "#316AC5"
var highlightText= "#FFFFFF"

var border       = "#A0A0A0"
var borderLight  = "#FFFFFF"
var borderDark   = "#696969"

var menuBg       = "#F0F0F0"
var videoBg      = "#000000"
var statusBg     = "#F0F0F0"

var fontPx       = 12
var fontSmallPx  = 11
var titlePx      = 14

var menuHeight   = 24
var controlHeight= 30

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
