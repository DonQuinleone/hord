import QtQuick
import QtQuick.Shapes

Shape {
    id: icon
    property string name
    property color colour
    readonly property var paths: ({
        expanded: "M6 9.5l6 6 6-6",
        collapsed: "M9.5 6l6 6-6 6",
        general: "M4 7h8M18 7h2M4 17h2M12 17h8M15 4v6M9 14v6",
        appearance: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18zM12 3v18M12 8h7.8M12 12.5h8.8M12 17h7",
        terminal: "M3 4.5h18v15H3zM7 9l3 3-3 3M12.5 15h4.5",
        keyboard: "M2 6h20v12H2zM6 10h.01M10 10h.01M14 10h.01M18 10h.01M7.5 14h9",
        hosts: "M3 5h18v6H3zM3 13h18v6H3zM7 8h.01M7 16h.01",
        tools: "M12 2.5c.8 5.6 3.9 8.7 9.5 9.5-5.6.8-8.7 3.9-9.5 9.5-.8-5.6-3.9-8.7-9.5-9.5 5.6-.8 8.7-3.9 9.5-9.5z",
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
