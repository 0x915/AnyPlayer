import QtQuick
import QtQuick.Window
import Cpap 1.0
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 侧板栏：纯容器（无自己的标题栏、无独立关闭按钮）。
// 标题与窗口边框归主窗体；开关走工具栏两端的按钮（悬浮模式另可按 Esc / 点面板外收起）。
Rectangle {
    id: root

    default property alias content: body.data

    /// 中缝拖动调整宽度：拖动的是面板的「内边缘」（中缝），
    /// 窗口外边缘保持不动，画面与面板重新分配空间。
    property bool seamResizable: false
    property int seamMinWidth: 200
    property int seamMaxWidth: 560
    /// 中缝把手下探/外伸的宽度：两侧都要够好按。
    /// 外伸部分压在画面上，内伸部分压在面板内容上 —— 只留 4px 时鼠标很难命中，
    /// 表现为「内边线拖不动」。
    property int seamGripWidth: 12
    /// 中缝在面板的哪一侧（左侧板栏 = 右边缘是中缝）
    property bool seamOnRight: false
    /// 与画面之间的分割线：宽度/颜色跟主窗体边框保持一致（由主窗体传入）
    property real separatorWidth: 2
    property color separatorColor: "#333333"
    /// 底部圆角（由使用方设置）：内容要让出同高度的空白，
    /// 否则内容自己的直角会盖住主窗体的圆角。
    /// 注意不能从 Rectangle 的 bottomLeftRadius/bottomRightRadius 反推 ——
    /// 它们是 FINAL 属性，绑定拿不到后续赋值。
    property int cornerInset: 0

    signal seamWidthChanged(int width)
    signal seamWidthCommitted(int width)

    color: Mpc.panel

    // 中缝（面板内边缘）拖动调宽。
    // 位移必须用**屏幕（全局）坐标**衡量：面板变宽时主窗体可能同时向外移动/缩放，
    // 场景坐标会跟着漂移，用场景坐标会形成正反馈（左板栏会一路跑到屏幕最左边）。
    // 这里用 MouseArea 而不是 DragHandler：触屏与鼠标走同一条路径，且行为可控。
    Item {
        id: seamGrip

        visible: root.seamResizable
        enabled: root.seamResizable
        z: 4
        width: root.seamGripWidth
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: root.seamOnRight ? undefined : parent.left
        anchors.right: root.seamOnRight ? parent.right : undefined
        // 外伸 1/3、内伸 2/3：内伸的那部分压在面板内容上，是主抓取区
        anchors.leftMargin: root.seamOnRight ? 0 : -Math.round(root.seamGripWidth / 3)
        anchors.rightMargin: root.seamOnRight ? -Math.round(root.seamGripWidth / 3) : 0

        /// 指针相对**窗口固定边**的偏移：拖动中那条边在屏幕上不动。
        ///   中缝在右侧（左侧板栏）→ 固定边是窗口左边缘，用场景 x 即可；
        ///   中缝在左侧（右侧板栏）→ 固定边是窗口右边缘，用「场景 x − 窗口宽」。
        /// 只用场景坐标（窗口内）与**窗口宽**（我们自己写下的值），不回读窗口位置，
        /// 也不读面板自己的宽 —— 面板宽度由绑定驱动，拖动中会滞后一帧，
        /// 拿它当原点会让 x 与 width 短暂不一致，从而形成新的反馈。
        function seamOffset(gripX) {
            const sceneX = mapToItem(null, gripX, 0).x
            if (root.seamOnRight)
                return sceneX
            const win = Window.window
            return sceneX - (win ? win.width : root.width)
        }

        MouseArea {
            id: seamArea

            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            cursorShape: Qt.SizeHorCursor
            // 打开 hover 才会稳定地更新光标形状（否则只有移动事件时才偶尔变一下）
            hoverEnabled: true
            preventStealing: true

            property real startWidth: 0
            property real startOffset: 0
            /// 最近一次请求的宽度：松手时 root.width 可能还没跟上（布局滞后一拍）
            property real lastWidth: 0

            onPressed: function (mouse) {
                seamArea.startWidth = root.width
                seamArea.lastWidth = root.width
                seamArea.startOffset = seamGrip.seamOffset(mouse.x)
            }
            onPositionChanged: function (mouse) {
                if (!pressed)
                    return
                const dx = seamGrip.seamOffset(mouse.x) - seamArea.startOffset
                const raw = root.seamOnRight ? (seamArea.startWidth + dx)
                                             : (seamArea.startWidth - dx)
                const want = Math.round(Math.max(root.seamMinWidth,
                                                 Math.min(root.seamMaxWidth, raw)))
                if (want !== Math.round(seamArea.lastWidth)) {
                    seamArea.lastWidth = want
                    root.seamWidthChanged(want)
                }
            }
            function commit() {
                root.seamWidthCommitted(Math.round(seamArea.lastWidth > 0
                                                   ? seamArea.lastWidth : root.width))
            }
            onReleased: seamArea.commit()
            onCanceled: seamArea.commit()
        }
    }

    Item {
        id: body
        anchors.fill: parent
        anchors.bottomMargin: root.cornerInset
    }

    // 与画面之间的分割线：属于侧板栏**顶层**（不是标签页内容），
    // 所以任何页签内容（含选中态的指示条）都盖不住它；宽度/颜色与主窗体边框一致。
    Rectangle {
        z: 2
        width: root.separatorWidth
        anchors.left: root.seamOnRight ? undefined : parent.left
        anchors.right: root.seamOnRight ? parent.right : undefined
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: root.separatorColor
    }

    // 侧栏输入槽（内容自行处理；未来可绑定列表滚动/右键菜单）
    InputScope {
        anchors.fill: parent
        scopeId: "sidepanel"
        capturesPointer: false
    }
}
