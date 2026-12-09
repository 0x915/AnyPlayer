import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// 内嵌 UI 模式的选项宿主：
//   mode = "floating"   桌面尺寸：可拖动/缩放/关闭的浮动面板
//   mode = "docked"     平板：右侧整高停靠面板（侧板栏形态）
//   mode = "fullscreen" 手机竖屏：全屏页面（返回按钮）
// 默认属性 content 放在标题栏下方的内容区。
Rectangle {
    id: root

    property string title
    property string mode: "floating"
    property bool showClose: true
    property bool resizable: true

    readonly property bool isFloating: mode === "floating"
    readonly property bool fullscreenMode: mode === "fullscreen"
    readonly property int headerHeight: fullscreenMode ? 44 : 36

    default property alias content: body.data

    signal closeRequested()

    property real pressX: 0
    property real pressY: 0
    property real startX: 0
    property real startY: 0

    width: 720
    height: 520
    radius: isFloating ? app.ui.radius : 0
    color: Mpc.face
    border.width: isFloating ? 1 : 0
    border.color: Mpc.lin("#4A4A4A")
    clip: true

    // 停靠模式的左侧分隔线
    Rectangle {
        visible: root.mode === "docked"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: Mpc.border
    }

    FocusScope {
        anchors.fill: parent
        focus: root.visible

        Column {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                id: titleBar
                width: parent.width
                height: root.headerHeight
                color: Mpc.panelHeader

                // 拖动（仅浮动模式）
                MouseArea {
                    id: dragArea
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    enabled: root.isFloating
                    onPressed: {
                        root.startX = root.x
                        root.startY = root.y
                        root.pressX = mouse.x
                        root.pressY = mouse.y
                    }
                    onPositionChanged: {
                        if (!pressed || !root.parent) return
                        const maxX = Math.max(0, root.parent.width - root.width)
                        const maxY = Math.max(0, root.parent.height - root.height)
                        root.x = Math.max(0, Math.min(maxX, root.startX + mouse.x - root.pressX))
                        root.y = Math.max(0, Math.min(maxY, root.startY + mouse.y - root.pressY))
                    }
                }

                // 返回（手机全屏）
                MpcIconButton {
                    anchors.left: parent.left
                    anchors.leftMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.fullscreenMode
                    iconSource: "qrc:/icons/prev.svg"
                    toolTip: qsTr("返回")
                    focusPolicy: Qt.NoFocus
                    implicitWidth: 32
                    implicitHeight: 32
                    onClicked: root.closeRequested()
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: root.fullscreenMode ? 44 : 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - (root.fullscreenMode ? 56 : (root.showClose ? 76 : 24))
                    text: root.title
                    color: Mpc.text
                    font.pixelSize: root.fullscreenMode ? 16 : 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                MpcIconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.showClose && !root.fullscreenMode
                    iconSource: "qrc:/icons/close.svg"
                    toolTip: qsTr("关闭")
                    focusPolicy: Qt.NoFocus
                    implicitWidth: 28
                    implicitHeight: 28
                    onClicked: root.closeRequested()
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Mpc.border
            }

            Item {
                id: body
                width: parent.width
                height: parent.height - root.headerHeight - 1
            }
        }
    }

    // 右下角缩放手柄（仅浮动模式）
    MouseArea {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 16
        height: 16
        visible: root.resizable && root.isFloating
        cursorShape: Qt.SizeFDiagCursor
        z: 5

        property real startW: 0
        property real startH: 0
        property real pressX: 0
        property real pressY: 0

        onPressed: {
            startW = root.width
            startH = root.height
            pressX = mouse.x
            pressY = mouse.y
        }
        onPositionChanged: {
            if (!pressed || !root.parent) return
            const maxW = root.parent.width - root.x
            const maxH = root.parent.height - root.y
            root.width = Math.max(360, Math.min(maxW, startW + mouse.x - pressX))
            root.height = Math.max(280, Math.min(maxH, startH + mouse.y - pressY))
        }

        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.width: 2
            border.color: Mpc.lin("#5A5A5A")
            radius: app.ui.radius
        }
    }
}



