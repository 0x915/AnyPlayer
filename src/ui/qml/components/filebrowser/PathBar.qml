import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../../theme/MpcTheme.js" as Mpc

// 路径栏：上级按钮 + 面包屑；点「✎」或双击面包屑切换成可编辑文本框（回车跳转）。
Item {
    id: root

    property string path: ""
    property bool canGoUp: false
    property bool editing: false
    readonly property var segments: root.splitPath(root.path)

    signal navigate(string path)
    signal goUp()

    implicitHeight: app.hasTouch ? 38 : 30

    function decodeSegment(segment) {
        try {
            return decodeURIComponent(segment)
        } catch (error) {
            return segment
        }
    }

    function splitPath(p) {
        if (!p || p.length === 0)
            return []
        const norm = p.replace(/\\/g, "/")
        const out = []
        const urlMatch = norm.match(/^([A-Za-z][A-Za-z0-9+.-]*):\/\/([^/]*)(\/.*)?$/)
        if (urlMatch) {
            const scheme = urlMatch[1].toLowerCase()
            const host = urlMatch[2]
            const rest = (urlMatch[3] || "").replace(/^\/+/, "")
            const parts = rest.length > 0
                        ? rest.split("/").filter(function (s) { return s.length > 0 })
                        : []
            if (scheme === "smb" || scheme === "smb1") {
                if (parts.length === 0)
                    return out
                // SMB 的第一段是共享名：第一颗面包屑就是共享根。
                let current = scheme + "://" + host + "/" + parts[0]
                out.push({ label: current, path: current })
                for (let i = 1; i < parts.length; ++i) {
                    current += "/" + parts[i]
                    out.push({ label: root.decodeSegment(parts[i]), path: current })
                }
                return out
            }
            let current = scheme + "://" + host
            out.push({ label: current, path: current })
            for (let i = 0; i < parts.length; ++i) {
                current += "/" + parts[i]
                out.push({ label: root.decodeSegment(parts[i]), path: current })
            }
            return out
        }
        if (norm.startsWith("//")) {
            const parts = norm.slice(2).split("/").filter(function (s) { return s.length > 0 })
            if (parts.length === 0)
                return out
            let label = "//" + parts[0]
            let current = label
            if (parts.length >= 2) {
                label += "/" + parts[1]
                current += "/" + parts[1]
            }
            out.push({ label: label, path: current })
            for (let i = 2; i < parts.length; ++i) {
                current += "/" + parts[i]
                out.push({ label: parts[i], path: current })
            }
            return out
        }
        const parts = norm.split("/")
        let current = ""
        for (let i = 0; i < parts.length; ++i) {
            const seg = parts[i]
            if (seg.length === 0) {
                if (i === 0 && norm.startsWith("/")) {
                    out.push({ label: "/", path: "/" })
                    current = "/"
                }
                continue
            }
            const isDrive = /^[A-Za-z]:$/.test(seg)
            if (current.length === 0)
                current = seg
            else if (current.endsWith("/"))
                current = current + seg
            else
                current = current + "/" + seg
            if (isDrive)
                current += "/"
            out.push({ label: seg, path: current })
        }
        return out
    }

    function startEdit() {
        root.editing = true
        Qt.callLater(function () {
            field.forceActiveFocus()
            field.selectAll()
        })
    }

    onPathChanged: {
        if (root.editing)
            field.text = root.path
    }

    RowLayout {
        anchors.fill: parent
        spacing: 4

        ToolChip {
            text: "↑"
            enabled: root.canGoUp
            toolTip: qsTr("上级目录")
            onClicked: root.goUp()
        }

        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.editing
            clip: true
            contentWidth: crumbRow.width
            contentHeight: height
            interactive: contentWidth > width
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            // 布局第一拍里 width 可能还是 0：延后到下一拍再定位到路径末尾（当前目录）。
            onContentWidthChanged: Qt.callLater(revealEnd)
            onWidthChanged: Qt.callLater(revealEnd)

            function revealEnd() {
                flick.contentX = Math.max(0, flick.contentWidth - flick.width)
            }

            Row {
                id: crumbRow
                height: flick.height
                spacing: 2

                Repeater {
                    model: root.segments
                    delegate: Row {
                        required property var modelData
                        required property int index
                        height: flick.height
                        spacing: 2

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            height: Math.max(0, flick.height - 4)
                            width: Math.min(crumbText.implicitWidth + 14, 200)
                            radius: app.ui.radius
                            color: crumbHover.hovered ? Mpc.faceHover : "transparent"

                            HoverHandler { id: crumbHover }

                            Text {
                                id: crumbText
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, 186)
                                text: modelData.label
                                color: Mpc.text
                                font.pixelSize: Mpc.fontPx
                                elide: Text.ElideMiddle
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: root.navigate(modelData.path)
                            }

                            TapHandler {
                                onDoubleTapped: root.startEdit()
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: index < root.segments.length - 1
                            text: "›"
                            color: Mpc.textDisabled
                            font.pixelSize: Mpc.fontPx
                        }
                    }
                }
            }
        }

        MpcTextField {
            id: field
            visible: root.editing
            Layout.fillWidth: true
            text: root.path
            placeholderText: qsTr("输入路径后回车")
            onAccepted: {
                root.navigate(text)
                root.editing = false
            }
            Keys.onEscapePressed: root.editing = false
            onActiveFocusChanged: if (!activeFocus && root.editing) root.editing = false
        }

        ToolChip {
            visible: !root.editing
            text: "✎"
            toolTip: qsTr("编辑路径（也可双击路径栏）")
            onClicked: root.startEdit()
        }
    }
}
