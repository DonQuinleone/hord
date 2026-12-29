import QtQuick
import Hord

// The window in small: the project list, a terminal where the cursor moves
// about, and the status bar, all as the settings have them.
Rectangle {
    id: preview
    required property Settings settings
    required property Workspace workspace
    required property real unit

    implicitHeight: terminal.implicitHeight + unit * 4.1
    color: settings.colours.ground
    clip: true
    // Only to look at.
    enabled: false
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("How the window looks")

    CursorSample {
        id: terminal
        anchors { left: projects.right; right: parent.right; top: parent.top; bottom: parent.bottom; bottomMargin: status.room }
        settings: preview.settings
    }
    ProjectList {
        id: projects
        visible: preview.settings.showProjects
        width: visible ? Math.min(implicitWidth, parent.width * 0.5) : 0
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; bottomMargin: status.room }
        settings: preview.settings
        workspace: preview.workspace
        unit: preview.unit
        // It would otherwise scroll to the terminal that is open.
        onHeightChanged: showFirst()
    }
    StatusBar {
        id: status
        anchors { right: parent.right; bottom: parent.bottom }
        settings: preview.settings
        workspace: preview.workspace
        terminal: null
        unit: preview.unit
    }
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border { width: 2; color: preview.settings.colours.line }
    }
}
