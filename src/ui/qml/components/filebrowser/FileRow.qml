import QtQuick
import QtQuick.Layouts
import "../../theme/MpcTheme.js" as Mpc

// 文件列表的一行：目录 / 独立文件 / 「视频组」组头（可折叠）/ 组内子项。
//
// 必填属性由模型角色自动绑定（名称与 C++ 角色名一致），QML 只负责呈现，
// 分组/排序/过滤规则全部在 C++ 模型里。
Item {
    id: row

    required property string name
    required property string path
    required property bool isDir
    required property string kind
    required property string sizeText
    required property string modifiedText
    required property string typeText
    required property bool isGroup
    required property bool isChild
    required property int depth
    required property int childCount
    required property bool expanded
    required property string groupKey
    required property int index

    property bool alternate: false
    /// 递归搜索结果：在名称后附带所在目录，便于区分同名文件
    property bool showParent: false
    property bool favorite: false
    /// 元数据列开关（由文件浏览器的「列」菜单控制；窄宽度下仍会自动隐藏以免挤压文件名）
    property bool typeColumn: true
    property bool sizeColumn: true
    property bool modifiedColumn: true
    property bool parentColumn: true
    property alias hovered: hover.hovered

    signal activated()
    signal toggled()
    signal favoriteToggled()
    signal contextRequested(real sceneX, real sceneY)

    implicitHeight: app.hasTouch ? 40 : 28
    height: implicitHeight

    function typeGlyph() {
        if (row.isGroup)
            return row.expanded ? "▾" : "▸"
        if (row.isDir)
            return "▣"
        switch (row.kind) {
        case "video": return "▶"
        case "audio": return "♪"
        case "subtitle": return "字"
        default: return "▸"
        }
    }

    function parentFolder(p) {
        if (!p)
            return ""
        const norm = p.replace(/\\/g, "/")
        const end = norm.lastIndexOf("/")
        if (end <= 0)
            return ""
        const start = norm.lastIndexOf("/", end - 1)
        return norm.substring(start + 1, end)
    }

    Rectangle {
        anchors.fill: parent
        color: row.hovered ? Mpc.faceHover
                           : (row.alternate ? Mpc.lin("#181818") : "transparent")
    }

    HoverHandler { id: hover }

    MouseArea {
        id: clickArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property bool longPressed: false

        onPressed: clickArea.longPressed = false
        onClicked: function (event) {
            if (clickArea.longPressed) {
                clickArea.longPressed = false   // 长按已弹出菜单，松手不再当作点击
                return
            }
            if (event.button === Qt.RightButton) {
                const p = row.mapToItem(null, event.x, event.y)
                row.contextRequested(p.x, p.y)
                return
            }
            if (row.isGroup)
                row.toggled()
            else
                row.activated()
        }
        // 触屏：长按等同右键
        onPressAndHold: function (event) {
            clickArea.longPressed = true
            const p = row.mapToItem(null, event.x, event.y)
            row.contextRequested(p.x, p.y)
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8 + row.depth * 18
        anchors.rightMargin: 8
        spacing: 6

        Text {
            Layout.preferredWidth: 14
            text: row.typeGlyph()
            color: row.isGroup || row.isDir ? Mpc.accent : Mpc.textDim
            font.pixelSize: row.isGroup ? 12 : 11
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 40
            text: row.name
            color: Mpc.text
            font.pixelSize: Mpc.fontPx
            font.weight: row.isGroup ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        Text {
            visible: row.showParent && row.parentColumn && row.width > 380
            Layout.preferredWidth: 110
            text: row.parentFolder(row.path)
            color: Mpc.textDisabled
            font.pixelSize: Mpc.fontSmallPx
            elide: Text.ElideMiddle
            verticalAlignment: Text.AlignVCenter
        }

        Rectangle {
            visible: row.isGroup
            Layout.preferredWidth: badgeText.implicitWidth + 10
            Layout.preferredHeight: 16
            radius: 8
            color: Mpc.lin("#22364D")
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: row.childCount
                color: Mpc.accent
                font.pixelSize: Mpc.fontSmallPx
            }
        }

        Text {
            visible: row.typeColumn && row.width > 400
            Layout.preferredWidth: 46
            text: row.typeText
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        Text {
            visible: row.sizeColumn && row.width > 320 && !row.isDir && row.sizeText.length > 0
            Layout.preferredWidth: 76
            text: row.sizeText
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        Text {
            visible: row.modifiedColumn && row.width > 520
            Layout.preferredWidth: 112
            text: row.modifiedText
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        Item {
            // 固定宽度的收藏槽：按钮只在悬停/已收藏时出现，但不改变列宽（否则列标题无法对齐）。
            Layout.preferredWidth: 28
            Layout.fillHeight: true

            ToolChip {
                anchors.centerIn: parent
                width: 28
                height: 22
                visible: !row.isGroup && !row.isDir && (row.hovered || row.favorite)
                text: row.favorite ? "★" : "☆"
                active: row.favorite
                toolTip: row.favorite ? qsTr("取消收藏") : qsTr("收藏")
                onClicked: row.favoriteToggled()
            }
        }
    }
}
