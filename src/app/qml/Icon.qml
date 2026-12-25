import QtQuick
import QtQuick.Shapes

Shape {
    id: icon
    property string name
    property color colour
    readonly property var paths: ({
        shell: "M4 6l6 6-6 6M12 18h8",
        host: "M3 5h18v6H3zM3 13h18v6H3zM7 8h.01M7 16h.01",
        claude: "M12 3v18M3 12h18M5.6 5.6l12.8 12.8M18.4 5.6L5.6 18.4",
        codex: "M12 2.8l8 4.6v9.2l-8 4.6-8-4.6V7.4zM12 12h.01",
        opencode: "M8 6l-5 6 5 6M16 6l5 6-5 6",
        gemini: "M12 2.5c.8 5.6 3.9 8.7 9.5 9.5-5.6.8-8.7 3.9-9.5 9.5-.8-5.6-3.9-8.7-9.5-9.5 5.6-.8 8.7-3.9 9.5-9.5z",
        tool: "M12 3l9 9-9 9-9-9z"
    })
    preferredRendererType: Shape.CurveRenderer
    Accessible.ignored: true

    ShapePath {
        scale: Qt.size(icon.width / 24, icon.height / 24)
        strokeColor: icon.colour
        strokeWidth: icon.width / 9.5
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: icon.paths[icon.name] ?? icon.paths.tool }
    }
}
