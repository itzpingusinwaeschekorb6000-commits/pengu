import QtQuick
import QtQuick.Shapes

// Small line icons drawn as vectors, so they look the same everywhere.
// Android's fonts lack symbols like ✕ ▾ ▴ and show empty boxes instead.
Item {
    id: icon
    // "close", "down", "up", "plus", "check", "stats", "settings", "friends"
    property string name: "close"
    property color color: Ui.text
    property real lineWidth: 2.4

    implicitWidth: 16
    implicitHeight: 16

    readonly property var paths: ({
        close: "M 6 6 L 18 18 M 18 6 L 6 18",
        down: "M 6 9 L 12 15 L 18 9",
        up: "M 6 15 L 12 9 L 18 15",
        plus: "M 12 5 L 12 19 M 5 12 L 19 12",
        check: "M 5 12 L 10 17 L 19 7",
        stats: "M 6 19 L 6 12 M 12 19 L 12 5 M 18 19 L 18 9",  // Bar chart
        settings: "M 4 7 L 20 7 M 4 17 L 20 17 M 9 4 L 9 10 M 15 14 L 15 20",  // Sliders
        // Two people: heads and shoulders.
        friends: "M 12 7.5 A 3.5 3.5 0 1 1 5 7.5 A 3.5 3.5 0 1 1 12 7.5 M 2.5 20 C 2.5 14.5 14.5 14.5 14.5 20 M 15 4.3 A 3.3 3.3 0 0 1 15 10.7 M 17.5 14.5 C 20 15.2 21.5 17 21.5 20"
    })

    Shape {
        // Drawn on a 24×24 grid and scaled to the icon's size.
        width: 24
        height: 24
        scale: Math.min(icon.width, icon.height) / 24
        transformOrigin: Item.TopLeft
        x: (icon.width - 24 * scale) / 2
        y: (icon.height - 24 * scale) / 2
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: icon.color
            strokeWidth: icon.lineWidth * 24 / Math.max(1, Math.min(icon.width, icon.height))
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: icon.paths[icon.name] || "" }
        }
    }
}
