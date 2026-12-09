import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Cpap 1.0
import "../theme/MpcTheme.js" as Mpc
import "ToolbarCatalog.js" as Toolbar

// 现代 MPC-HC 底部工具栏：布局由 ui/toolbar/layout 驱动，可在选项中调整。
Rectangle {
    id: root

    color: Mpc.face
    implicitHeight: 44
    readonly property bool hovered: hoverHandler.hovered
    readonly property bool compact: root.width < 720
    property int settingsRevision: 0
    property var firstFocusItem: null

    // 底部两角：只有在这一侧没有侧板栏时，才是主窗体的角，需要跟着圆角走。
    readonly property var shellWindow: Window.window
    readonly property int shellRadius:
        (shellWindow && shellWindow.windowRadius !== undefined) ? shellWindow.windowRadius : 0
    readonly property bool dockOpen: !!shellWindow && shellWindow.dockSpan > 0
    bottomLeftRadius: (dockOpen && shellWindow.dockOnLeft) ? 0 : shellRadius
    bottomRightRadius: (dockOpen && !shellWindow.dockOnLeft) ? 0 : shellRadius
    antialiasing: true

    readonly property var layoutModel: {
        settingsRevision
        return Toolbar.parse(app.settings.get("ui/toolbar/layout", Toolbar.defaultLayout))
    }

    function settingInt(key, fallback) {
        settingsRevision
        return app.settings.get(key, fallback)
    }

    Connections {
        target: app.settings
        function onChanged(key, value) { root.settingsRevision++ }
    }

    HoverHandler { id: hoverHandler }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Mpc.border
    }

    function focusFirst() {
        if (root.firstFocusItem)
            root.firstFocusItem.forceActiveFocus()
    }

    function run(cfg) {
        if (!cfg) return
        switch (cfg.action) {
        case "open": app.requestOpenFile(); break
        case "seekSmallBack": app.player.seekBy(-root.settingInt("playback/seekSmall", 5000)); break
        case "seekSmallFwd": app.player.seekBy(root.settingInt("playback/seekSmall", 5000)); break
        case "seekLargeBack": app.player.seekBy(-root.settingInt("playback/seekLarge", 30000)); break
        case "seekLargeFwd": app.player.seekBy(root.settingInt("playback/seekLarge", 30000)); break
        case "play": app.player.togglePause(); break
        case "stop": app.player.stop(); break
        case "mute": app.player.setMuted(!app.player.muted); break
        case "panel": app.sidePanelVisible = !app.sidePanelVisible; break
        // 只有一条侧板栏：两个端点按钮都在开关它（只会显示与停靠侧匹配的那个）
        case "panelLeft": app.sidePanelVisible = !app.sidePanelVisible; break
        case "fullscreen": app.toggleFullscreen(); break
        case "settings": app.requestOptions(); break
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 10
        spacing: 2

        Repeater {
            model: root.layoutModel

            delegate: Loader {
                id: loader

                required property var modelData
                property var cfg: modelData

                sourceComponent: !cfg ? null
                    : cfg.kind === "icon" ? iconComp
                    : cfg.kind === "time" ? timeComp
                    : cfg.kind === "volume" ? volumeComp
                    : cfg.kind === "percent" ? percentComp
                    : cfg.kind === "spacer" ? spacerComp
                    : separatorComp

                visible: !!cfg && (!root.compact || !cfg.compactHidden)
                         && !(cfg.id === "playlist" && root.width < 520)
                         // 侧板栏只有一个按钮：只显示与停靠侧匹配的那一端
                         && !(cfg.id === "panelLeft" && app.dockSide !== "left")
                         && !(cfg.id === "playlist" && app.dockSide !== "right")
                Layout.alignment: Qt.AlignVCenter
                Layout.fillWidth: cfg && cfg.kind === "spacer"
                Layout.preferredWidth: !cfg ? 0
                    : cfg.kind === "volume" ? 92
                    : cfg.kind === "time" ? (root.compact ? 88 : 104)
                    : cfg.kind === "percent" ? 38
                    : cfg.kind === "separator" ? 1
                    : cfg.kind === "spacer" ? 10
                    : -1
                Layout.preferredHeight: !cfg ? 0
                    : cfg.kind === "separator" ? 22
                    : -1

                onLoaded: {
                    if (!item) return
                    item.cfg = loader.cfg
                    if (loader.cfg && loader.cfg.id === "play")
                        root.firstFocusItem = item
                    else if (!root.firstFocusItem)
                        root.firstFocusItem = item
                }
            }
        }
    }

    Component {
        id: iconComp

        MpcIconButton {
            id: button

            property var cfg

            iconSource: cfg && cfg.id === "play"
                        ? (app.player.playing ? "qrc:/icons/pause.svg" : "qrc:/icons/play.svg")
                        : cfg && cfg.id === "mute"
                          ? (app.player.muted ? "qrc:/icons/mute.svg" : "qrc:/icons/volume.svg")
                          : (cfg ? cfg.icon : "")
            toolTip: cfg ? cfg.label : ""
            active: !!cfg && (((cfg.id === "playlist" || cfg.id === "panelLeft")
                               && app.sidePanelVisible)
                              || (cfg.id === "fullscreen" && app.fullscreen))
            onClicked: root.run(button.cfg)
        }
    }

    Component {
        id: timeComp

        Text {
            property var cfg

            text: Mpc.time(app.player.positionMs) + " / " + Mpc.time(app.player.durationMs)
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignLeft
            elide: Text.ElideRight
        }
    }

    Component {
        id: volumeComp

        MpcSlider {
            id: volumeSlider

            property var cfg

            from: 0
            to: 100
            implicitHeight: 18

            Binding on value {
                when: !volumeSlider.pressed
                value: app.player.volume
                restoreMode: Binding.RestoreNone
            }
            onMoved: app.player.setVolume(value)
        }
    }

    Component {
        id: percentComp

        Text {
            property var cfg

            text: Math.round(app.player.volume) + "%"
            color: Mpc.textDim
            font.pixelSize: Mpc.fontSmallPx
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }
    }

    Component {
        id: spacerComp

        Item {
            property var cfg
            width: 10
            height: 1
        }
    }

    Component {
        id: separatorComp

        Item {
            property var cfg
            width: 1
            height: 22

            Rectangle {
                anchors.centerIn: parent
                width: 1
                height: 16
                color: Mpc.border
            }
        }
    }

    // 工具栏输入槽（按钮自行处理；未来可绑定滚轮/右键）
    InputScope {
        anchors.fill: parent
        scopeId: "toolbar"
        capturesPointer: false
    }
}
