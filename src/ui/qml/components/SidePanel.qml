import QtQuick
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
    /// 中缝在面板的哪一侧（左侧板栏 = 右边缘是中缝）
    property bool seamOnRight: false
    /// 与画面之间的分割线：宽度/颜色跟主窗体边框保持一致（由主窗体传入）
    property real separatorWidth: 2
    property color separatorColor: "#333333"

    signal seamWidthChanged(int width)
    signal seamWidthCommitted(int width)

    color: Mpc.panel

    // 中缝（面板内边缘）拖动调宽：用 DragHandler 取场景坐标，
    // 不依赖 MouseArea 的手柄内坐标（面板自身变宽时那套坐标会漂移）。
    Item {
        id: seamGrip

        visible: root.seamResizable
        enabled: root.seamResizable
        z: 4
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: root.seamOnRight ? undefined : parent.left
        anchors.right: root.seamOnRight ? parent.right : undefined
        anchors.leftMargin: root.seamOnRight ? 0 : -4
        anchors.rightMargin: root.seamOnRight ? -4 : 0

        DragHandler {
            target: null
            property real startWidth: 0
            property real pressSceneX: 0
            /// 最近一次请求的宽度：松手时 root.width 可能还没跟上（布局滞后一拍），
            /// 以它为准写回设置。
            property real lastWidth: 0

            onActiveChanged: {
                if (active) {
                    startWidth = root.width
                    lastWidth = root.width
                    pressSceneX = centroid.scenePosition.x
                } else {
                    root.seamWidthCommitted(Math.round(lastWidth > 0 ? lastWidth : root.width))
                }
            }
            onCentroidChanged: {
                if (!active)
                    return
                const dx = centroid.scenePosition.x - pressSceneX
                const raw = root.seamOnRight ? (startWidth + dx) : (startWidth - dx)
                const want = Math.round(Math.max(root.seamMinWidth,
                                                 Math.min(root.seamMaxWidth, raw)))
                if (want !== Math.round(root.width)) {
                    lastWidth = want
                    root.seamWidthChanged(want)
                }
            }
        }

        HoverHandler {
            cursorShape: Qt.SizeHorCursor
        }
    }

    Item {
        id: body
        anchors.fill: parent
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
