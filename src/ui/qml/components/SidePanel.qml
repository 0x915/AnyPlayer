import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Cpap 1.0
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 右侧面板：纯容器，调用方通过默认属性往里放内容
Rectangle {
    id: root

    property string title: qsTr("播放列表")
    default property alias content: body.data

    /// 中缝拖动调整宽度：拖动的是面板的「内边缘」（中缝），
    /// 窗口外边缘保持不动，画面与面板重新分配空间。
    property bool seamResizable: false
    property int seamMinWidth: 200
    property int seamMaxWidth: 560
    /// 中缝在面板的哪一侧（左侧板栏 = 右边缘是中缝）
    property bool seamOnRight: false

    signal seamWidthChanged(int width)
    signal seamWidthCommitted(int width)

    signal closeRequested()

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

    Rectangle {
        width: 1
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: Mpc.border
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: Mpc.panelHeader

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: root.title
                    color: Mpc.text
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                MpcIconButton {
                    iconSource: "qrc:/icons/close.svg"
                    toolTip: qsTr("收起面板")
                    implicitWidth: 26
                    implicitHeight: 26
                    onClicked: root.closeRequested()
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Mpc.border
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    // 侧栏输入槽（内容自行处理；未来可绑定列表滚动/右键菜单）
    InputScope {
        anchors.fill: parent
        scopeId: "sidepanel"
        capturesPointer: false
    }
}
