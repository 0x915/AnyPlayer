import QtQuick
import QtQuick.Controls
import "../theme/MpcTheme.js" as Mpc

// MPC-HC 风格选项树：可展开的分组 + 页面叶子。
ListView {
    id: root

    property var nodes: []
    property int currentPage: 0
    property var expandedKeys
    property var flatItems

    signal pageActivated(int page)

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    focus: true

    function isExpanded(node) {
        const v = expandedKeys ? expandedKeys[node.key] : undefined
        return v === undefined ? !!node.expanded : !!v
    }

    function toggle(node) {
        const next = {}
        if (expandedKeys) {
            for (const k in expandedKeys)
                next[k] = expandedKeys[k]
        }
        next[node.key] = !isExpanded(node)
        expandedKeys = next
        rebuild()
        root.forceActiveFocus()
    }

    function rebuild() {
        const out = []
        for (let i = 0; i < nodes.length; i++) {
            const g = nodes[i]
            if (g.page !== undefined && g.page >= 0) {
                out.push({ group: false, label: g.label, key: g.key, depth: 0, page: g.page, expanded: false })
                continue
            }
            const exp = isExpanded(g)
            out.push({ group: true, label: g.label, key: g.key, depth: 0, page: -1, expanded: exp })
            if (exp) {
                const kids = g.children || []
                for (let j = 0; j < kids.length; j++) {
                    out.push({ group: false, label: kids[j].label,
                               key: g.key + "/" + kids[j].page,
                               depth: 1, page: kids[j].page, expanded: false })
                }
            }
        }
        model = out
        flatItems = out
    }

    function activate(page) {
        // 不直接给 currentPage 赋值：它绑定自父面板，由 pageActivated→selectPage 驱动。
        root.pageActivated(page)
    }

    function revealPage(page) {
        for (let i = 0; i < flatItems.length; i++) {
            const d = flatItems[i]
            if (d && !d.group && d.page === page) {
                // 连同父分组一起显示，避免分组标题被滚出可视区
                const row = (d.depth > 0 && i > 0) ? i - 1 : i
                root.positionViewAtIndex(row, ListView.Beginning)
                break
            }
        }
    }

    onNodesChanged: rebuild()
    Component.onCompleted: {
        if (!expandedKeys)
            expandedKeys = ({})
        rebuild()
    }

    function moveSelection(delta) {
        const total = root.flatItems.length
        if (total === 0) return
        let idx = root.currentIndex < 0 ? 0 : root.currentIndex + delta
        idx = Math.max(0, Math.min(total - 1, idx))
        root.currentIndex = idx
        root.positionViewAtIndex(idx, ListView.Contain)
    }

    delegate: Rectangle {
        id: item

        required property var modelData
        required property int index

        width: root.width
        height: app.hasTouch ? 38 : 28
        radius: app.ui.radius
        color: {
            if (!modelData.group && modelData.page === root.currentPage) return Mpc.highlight
            if (hover.hovered) return Mpc.lin("#262626")
            return "transparent"
        }

        HoverHandler { id: hover }

        Row {
            anchors.fill: parent
            anchors.leftMargin: 6 + modelData.depth * 14
            anchors.rightMargin: 6
            spacing: 4

            Text {
                width: 14
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.group ? (modelData.expanded ? "▾" : "▸") : ""
                color: Mpc.textDim
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
            }

            Text {
                width: parent.width - 18
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.label
                color: (!modelData.group && modelData.page === root.currentPage)
                       ? Mpc.highlightText : Mpc.text
                font.pixelSize: Mpc.fontPx
                font.weight: modelData.group ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: {
                root.forceActiveFocus()
                root.currentIndex = index
                if (modelData.group) root.toggle(modelData)
                else root.activate(modelData.page)
            }
        }
    }

    Keys.onUpPressed: moveSelection(-1)
    Keys.onDownPressed: moveSelection(1)
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_Home) {
            moveSelection(-root.flatItems.length)
            event.accepted = true
        } else if (event.key === Qt.Key_End) {
            moveSelection(root.flatItems.length)
            event.accepted = true
        }
    }
    Keys.onReturnPressed: {
        const d = root.flatItems[root.currentIndex]
        if (d) {
            if (d.group) root.toggle(d)
            else root.activate(d.page)
        }
    }
    Keys.onEnterPressed: {
        const d = root.flatItems[root.currentIndex]
        if (d) {
            if (d.group) root.toggle(d)
            else root.activate(d.page)
        }
    }
}
