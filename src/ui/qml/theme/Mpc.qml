// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 主题单例：QML 里所有 Mpc.xxx 都指向这里。
//
// 之所以做成 QML 单例而不是纯 JS 库：HDR 的 UI 白点可以由用户调（绝对值 nits），
// 改设置必须实时生效；.pragma library 的模块变量只在加载时求值一次，没有变更通知。
// 这里把"原始 sRGB 常量"（MpcTheme.js）按当前系数换算成颜色属性，系数一变，
// 所有绑定自动重算。
pragma Singleton

import QtQuick

import "MpcTheme.js" as Palette

QtObject {
    id: root

    /// 是否线性（scRGB）交换链。只有这种交换链才需要把 sRGB 颜色解码成线性光。
    readonly property bool linearSwapchain: app ? app.hdrUiSupported : false

    /// UI 白点（nits）：sRGB 1.0 应当显示成多亮。关闭映射时固定为 80（scRGB 基准）。
    readonly property real whiteNits: app ? app.hdrUiWhiteNits : 80

    /// 换算系数 = UI 白点 / 80。非线性交换链时恒为 1（此时不做任何换算）。
    readonly property real scale: root.linearSwapchain ? Math.max(1, root.whiteNits) / 80.0 : 1.0

    /// sRGB 颜色 → 当前交换链的颜色空间（线性交换链下做 sRGB→线性 + 白点缩放）。
    function lin(color) {
        return root.linearSwapchain ? Palette.lin(color, root.scale) : color
    }

    readonly property color bg: root.lin(Palette.bg)
    readonly property color face: root.lin(Palette.face)
    readonly property color faceHover: root.lin(Palette.faceHover)
    readonly property color facePressed: root.lin(Palette.facePressed)
    readonly property color faceSunken: root.lin(Palette.faceSunken)
    readonly property color panel: root.lin(Palette.panel)
    readonly property color panelHeader: root.lin(Palette.panelHeader)

    readonly property color text: root.lin(Palette.text)
    readonly property color textDisabled: root.lin(Palette.textDisabled)
    readonly property color textDim: root.lin(Palette.textDim)

    readonly property color accent: root.lin(Palette.accent)
    readonly property color highlight: root.lin(Palette.highlight)
    readonly property color highlightText: root.lin(Palette.highlightText)

    readonly property color border: root.lin(Palette.border)
    readonly property color borderLight: root.lin(Palette.borderLight)
    readonly property color borderDark: root.lin(Palette.borderDark)

    readonly property color menuBg: root.lin(Palette.menuBg)
    readonly property color videoBg: root.lin(Palette.videoBg)
    readonly property color statusBg: root.lin(Palette.statusBg)

    // ---- 尺寸常量 ----
    readonly property int fontPx: Palette.fontPx
    readonly property int fontSmallPx: Palette.fontSmallPx
    readonly property int titlePx: Palette.titlePx
    readonly property int menuHeight: Palette.menuHeight
    readonly property int controlHeight: Palette.controlHeight
    readonly property int toolSize: Palette.toolSize

    // ---- 纯函数转发（时间格式化）----
    function time(ms) { return Palette.time(ms) }
    function timeMs(ms) { return Palette.timeMs(ms) }
    function timeHms(ms) { return Palette.timeHms(ms) }
}
