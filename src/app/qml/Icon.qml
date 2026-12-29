import QtQuick
import QtQuick.Shapes

Shape {
    id: icon
    property string name
    property color colour
    readonly property var paths: ({
        expanded: "M6 9.5l6 6 6-6",
        up: "M6 14.5l6-6 6 6",
        general: "M4 7h8M18 7h2M4 17h2M12 17h8M15 4v6M9 14v6",
        appearance: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18zM12 3v18M12 8h7.8M12 12.5h8.8M12 17h7",
        behaviour: "M8 7h8a5 5 0 0 1 0 10H8a5 5 0 0 1 0-10zM16 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z",
        redaction: "M3 8.5h18v7H3zM7 12h.01M10.3 12h.01M13.7 12h.01M17 12h.01",
        keyboard: "M2 6h20v12H2zM6 10h.01M10 10h.01M14 10h.01M18 10h.01M7.5 14h9",
        hosts: "M3 5h18v6H3zM3 13h18v6H3zM7 8h.01M7 16h.01",
        tools: "M12 2.5c.8 5.6 3.9 8.7 9.5 9.5-5.6.8-8.7 3.9-9.5 9.5-.8-5.6-3.9-8.7-9.5-9.5 5.6-.8 8.7-3.9 9.5-9.5z",
        branch: "M7 8.5v7M7 8.5a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5zM7 20.5a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5zM17 9.5a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5zM17 9.5c0 4-4 5-9 6.5",
        folder: "M3 19V5h6.5l2 2.5H21V19z",
        ok: "M4.5 12.5l5 5L19.5 7",
        failed: "M6 6l12 12M18 6L6 18",
        running: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17zM12 7.5V12l3 2.5",
        shell: "M4 6l6 6-6 6M12 18h8",
        macro: "M7 4.5l11.5 7.5-11.5 7.5z",
        macros: "M7 4.5l11.5 7.5-11.5 7.5z",
        host: "M3 5h18v6H3zM3 13h18v6H3zM7 8h.01M7 16h.01",
        tool: "M12 3l9 9-9 9-9-9z"
    })
    readonly property var logo: Logos.shapes(name)
    preferredRendererType: Shape.CurveRenderer
    Accessible.ignored: true

    ShapePath {
        scale: Qt.size(icon.width / 24, icon.height / 24)
        strokeColor: icon.colour
        strokeWidth: icon.width / 9.5
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: icon.logo.length ? "" : icon.paths[icon.name] ?? icon.paths.tool }
    }
    // A logo is filled, in up to three parts that may lie on each other.
    component Part: ShapePath {
        id: part
        property string path
        scale: Qt.size(icon.width / 24, icon.height / 24)
        strokeColor: "transparent"
        fillColor: icon.colour
        fillRule: ShapePath.OddEvenFill
        PathSvg { path: part.path }
    }
    Part { path: icon.logo[0] ?? "" }
    Part { path: icon.logo[1] ?? "" }
    Part { path: icon.logo[2] ?? "" }
}
