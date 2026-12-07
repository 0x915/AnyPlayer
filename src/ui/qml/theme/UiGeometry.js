// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 侧板栏 / 主窗体几何：UI 的唯一状态源。
//
// 与 scripts/ui-geometry-model.py 一一对应（先模型、后实装；模型的随机序列自检覆盖
// 4000 步操作与全部不变量）。QML 里每一处布局都必须从这里读，不再各自维护
// 「已用宽度」计数器 —— 那正是之前出现「中缝卡住 / 右板栏宽度归零 / 布局错位」的根因。
//
// 状态字段：
//   x/y/w/h     主窗体（逻辑像素）
//   left/right  已生效的左右板栏宽度（0 = 未显示；悬浮面板不计入）
//   dockLeft/dockRight  期望宽度（持久化；开关面板时不清零）
//   work        当前屏幕工作区
//
// 派生量：
//   video   = w - left - right         视频 + 控制条那一列
//   videoX  = x + left                 视频列的屏幕左边缘

.pragma library

var MIN_LEFT = 160
var MIN_RIGHT = 200
var MIN_WINDOW = 640
var MIN_VIDEO = 160

function make(work, videoW, videoX, dockLeft, dockRight, leftOn, rightOn, h) {
    var left = leftOn ? dockLeft : 0
    var right = rightOn ? dockRight : 0
    var w = videoW + left + right
    var x = videoX - left
    x = Math.min(x, work.x + work.width - w)
    x = Math.max(x, work.x)
    w = Math.min(w, work.x + work.width - x)
    return { x: x, y: work.y, w: w, h: h, left: left, right: right,
             dockLeft: dockLeft, dockRight: dockRight, work: work }
}

function video(g) { return g.w - g.left - g.right }
function videoX(g) { return g.x + g.left }

function with_(g, fields) {
    var out = {}
    for (var k in g)
        out[k] = g[k]
    for (var f in fields)
        out[f] = fields[f]
    return out
}

/// 开关左板栏：视频列的屏幕位置与宽度不变（余量不足时只能平移，宽度仍不变）。
function setLeftVisible(g, on) {
    var target = on ? g.dockLeft : 0
    var d = target - g.left
    if (d === 0)
        return g
    var shift = d
    if (d > 0)
        shift = Math.min(d, Math.max(0, g.x - g.work.x))
    return with_(g, { x: g.x - shift, w: g.w + d, left: target })
}

/// 开关右板栏：视频列位置与宽度不变，只改窗口宽度（受右边界限制）。
function setRightVisible(g, on) {
    var target = on ? g.dockRight : 0
    var d = target - g.right
    if (d === 0)
        return g
    if (d > 0) {
        d = Math.min(d, Math.max(0, g.work.x + g.work.width - (g.x + g.w)))
        target = g.right + d
    }
    return with_(g, { w: g.w + d, right: target })
}

/// 拖左板栏中缝：左边缘（固定边）永不动。
/// 加宽时右边缘先跟着右移；右边缘贴住工作区后，多出来的宽度从画面里让出
/// （画面不小于 MIN_VIDEO）—— 中缝永远跟着指针，固定边也不会被推动。
function resizeLeftTo(g, target) {
    var d = Math.max(MIN_LEFT, target) - g.left
    if (d === 0)
        return g
    if (d > 0) {
        var grow = Math.min(d, Math.max(0, g.work.x + g.work.width - (g.x + g.w)))
        var squeeze = Math.min(d - grow, Math.max(0, video(g) - MIN_VIDEO))
        var applied = grow + squeeze
        if (applied === 0)
            return g
        return with_(g, { w: g.w + grow, left: g.left + applied })
    }
    d = Math.max(d, Math.min(MIN_WINDOW - g.w, 0))
    if (d === 0)
        return g
    return with_(g, { w: g.w + d, left: g.left + d })
}

/// 拖右板栏中缝：右边缘（固定边）永不动。
function resizeRightTo(g, target) {
    var d = Math.max(MIN_RIGHT, target) - g.right
    if (d === 0)
        return g
    if (d > 0) {
        var grow = Math.min(d, Math.max(0, g.x - g.work.x))
        var squeeze = Math.min(d - grow, Math.max(0, video(g) - MIN_VIDEO))
        var applied = grow + squeeze
        if (applied === 0)
            return g
        return with_(g, { x: g.x - grow, w: g.w + grow, right: g.right + applied })
    }
    d = Math.max(d, Math.min(MIN_WINDOW - g.w, 0))
    if (d === 0)
        return g
    return with_(g, { x: g.x - d, w: g.w + d, right: g.right + d })
}

/// 固定窗口（最大化/全屏/内嵌）：窗口尺寸不归 App 管，面板只能从视频里挖。
function setLeftVisibleFixed(g, on) {
    return with_(g, { left: on ? g.dockLeft : 0 })
}

function setRightVisibleFixed(g, on) {
    return with_(g, { right: on ? g.dockRight : 0 })
}

function resizeLeftFixed(g, target) {
    target = Math.max(MIN_LEFT, Math.min(target, g.w - g.right - 160))
    return with_(g, { left: target })
}

function resizeRightFixed(g, target) {
    target = Math.max(MIN_RIGHT, Math.min(target, g.w - g.left - 160))
    return with_(g, { right: target })
}

/// 窗口被其它途径改变（缩放边缘/最大化/还原/外部移动）后，把几何同步进模型。
function withWindow(g, x, y, w, h, work) {
    return with_(g, { x: x, y: y, w: w, h: h, work: work })
}

/// 仅更新工作区（换屏幕/改缩放）。
function withWork(g, work) {
    return with_(g, { work: work })
}

/// 只改期望宽度（保存设置后同步），不影响已生效宽度。
function withDocks(g, dockLeft, dockRight) {
    return with_(g, { dockLeft: dockLeft, dockRight: dockRight })
}
