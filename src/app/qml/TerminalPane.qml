import QtQuick
import Hord

// One of the terminals in the window.
TerminalView {
    id: pane
    required property Workspace workspace
    required property int index
    required property real unit
    readonly property var shown: workspace.panes[index] ?? null
    readonly property bool current: index === workspace.pane
    readonly property real line: 2

    // Whole pixels, with room for the line before the next one.
    function edge(at, length) { return at > 0.9999 ? length : Math.round(at * length); }
    readonly property rect place: shown?.place ?? Qt.rect(0, 0, 1, 1)
    x: edge(place.x, parent.width)
    y: edge(place.y, parent.height)
    width: edge(place.right, parent.width) - x - (place.right > 0.9999 ? 0 : line)
    height: edge(place.bottom, parent.height) - y - (place.bottom > 0.9999 ? 0 : line)

    // For a new terminal. The size stays as it is, since programs are told it.
    function appear() { arrival.restart(); }
    transform: Translate { id: rise }
    ParallelAnimation {
        id: arrival
        NumberAnimation { target: pane; property: "opacity"; from: 0; to: 1; duration: pane.settings.motion }
        NumberAnimation { target: rise; property: "y"; from: pane.unit; to: 0; duration: pane.settings.motion; easing.type: Easing.OutCubic }
        NumberAnimation { target: glow; property: "opacity"; from: 1; to: 0; duration: pane.settings.motion * 4; easing.type: Easing.InQuad }
    }

    session: shown?.session ?? null
    accent: settings.projectColours[workspace.projectColour]
    onActiveFocusChanged: if (activeFocus) workspace.selectPane(index)
    Accessible.role: Accessible.Terminal
    Accessible.name: session?.name ?? ""

    function openFind() { find.open(); }
    Connections {
        target: pane
        function onSessionChanged() { find.visible = false; }
    }

    Rectangle {
        objectName: "frame"
        anchors.fill: parent
        visible: pane.current && pane.workspace.panes.length > 1
        color: "transparent"
        border { width: 3; color: pane.accent }
    }
    Rectangle {
        id: glow
        objectName: "glow"
        anchors.fill: parent
        visible: opacity > 0
        opacity: 0
        color: "transparent"
        border { width: Math.max(3, pane.unit * 0.3); color: pane.accent }
    }
    Rectangle {
        objectName: "address"
        visible: pane.linkAddress
        // Out of the way of the link.
        anchors { left: parent.left; top: pane.linkIsLow ? parent.top : undefined; bottom: pane.linkIsLow ? undefined : parent.bottom }
        width: Math.min(Math.ceil(address.implicitWidth + pane.unit * 1.2) + 1, parent.width)
        height: address.height + pane.unit * 0.6
        color: pane.settings.colours.raised
        border { width: 1; color: pane.settings.colours.line }
        Text {
            id: address
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: pane.unit * 0.6 }
            text: pane.linkAddress
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: pane.settings.colours.text
            font.pixelSize: pane.unit
        }
    }
    FindBar {
        id: find
        objectName: "findBar"
        terminal: pane
        settings: pane.settings
        unit: pane.unit
    }
}
