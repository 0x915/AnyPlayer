import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 纯视觉远程光标：不接收任何输入，不改变布局。
// 鼠标 = 实心圆；触摸/笔 = 空心圆；触摸长按 = 空心进度弧。
Item {
    id: root

    property QtObject model: null

    width: 0
    height: 0
    enabled: false
    visible: model ? model.visible : false

    readonly property real cx: model ? model.x : 0
    readonly property real cy: model ? model.y : 0
    readonly property string dev: model ? model.device : "mouse"

    // ---- 鼠标：实心 ----
    Rectangle {
        visible: root.dev === "mouse"
        width: 12
        height: 12
        radius: app.ui.radius
        x: root.cx - width / 2
        y: root.cy - height / 2
        color: Mpc.accent
    }

    // ---- 触摸 / 笔：空心 + 长按进度弧 ----
    Rectangle {
        id: ring
        visible: root.dev !== "mouse"
        width: 28
        height: 28
        radius: app.ui.radius
        x: root.cx - width / 2
        y: root.cy - height / 2
        color: "transparent"
        border.width: 2
        border.color: Mpc.accent
        scale: root.model && root.model.pressed ? 0.85 : 1.0
        Behavior on scale { NumberAnimation { duration: 80 } }

        Canvas {
            id: progress
            anchors.fill: parent
            visible: root.dev !== "mouse"
            onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                const p = root.model ? root.model.longPressProgress : 0;
                if (p <= 0) return;
                const radius = Math.min(width, height) / 2 - 3;
                const center = width / 2;
                ctx.beginPath();
                ctx.arc(center, center, radius,
                        -Math.PI / 2, -Math.PI / 2 + p * Math.PI * 2, false);
                ctx.lineWidth = 3;
                ctx.strokeStyle = Mpc.accent;
                ctx.stroke();
            }
            Connections {
                target: root.model
                function onChanged() { progress.requestPaint(); }
            }
        }
    }

    // ---- 点击涟漪 ----
    Rectangle {
        id: ripple
        width: 28
        height: 28
        radius: app.ui.radius
        x: root.cx - width / 2
        y: root.cy - height / 2
        color: "transparent"
        border.width: 2
        border.color: Mpc.accent
        opacity: 0
        transformOrigin: Item.Center

        ParallelAnimation {
            id: rippleAnim
            NumberAnimation {
                target: ripple
                property: "scale"
                from: 0.8
                to: 1.8
                duration: 220
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: ripple
                property: "opacity"
                from: 0.8
                to: 0
                duration: 220
            }
        }
    }

    Connections {
        target: root.model
        function onTapPulseChanged() {
            ripple.scale = 0.8;
            ripple.opacity = 0.8;
            rippleAnim.restart();
        }
    }

    // ---- 远程标记 ----
    Rectangle {
        visible: root.model && root.model.visible
        x: root.cx + 14
        y: root.cy + 10
        width: remoteLabel.implicitWidth + 10
        height: 18
        radius: app.ui.radius
        color: Mpc.lin("#CC1F3A5F")
        Text {
            id: remoteLabel
            anchors.centerIn: parent
            text: "REMOTE"
            color: Mpc.lin("#B8D8FF")
            font.pixelSize: 9
            font.bold: true
        }
    }
}
