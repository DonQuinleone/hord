import QtQuick
import QtQuick.Controls.Basic
import Hord

Rectangle {
    id: list
    required property Settings settings
    required property Workspace workspace
    required property real unit
    signal chosen()
    signal menuWanted(string kind, int row, point at)

    // The width while the edge is being dragged.
    property real dragged: -1
    readonly property bool compact: dragged >= 0 ? dragged < unit * 7 : settings.compactProjects
    implicitWidth: compact ? unit * 3.8 : Math.min(dragged >= 0 ? Math.max(dragged, unit * 8) : unit * settings.projectWidth, Window.width * 0.6)
    color: settings.colours.panel

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: at => list.menuWanted("list", -1, at.scenePosition)
    }
    // The row being dragged, and the one it would go before.
    property int carried: -1
    property int landing: -1
    Connections {
        target: list.workspace
        function onModelReset() { list.carried = list.landing = -1; }
    }
    ListView {
        id: view
        anchors.fill: parent
        anchors.topMargin: list.unit * 0.6
        model: list.workspace
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Projects")

        delegate: Rectangle {
            id: row
            required property int index
            required property string kind
            required property string name
            required property int colour
            required property string icon
            required property string state
            required property int count
            required property int number
            required property bool current
            required property bool collapsed
            readonly property bool project: kind === "project"
            readonly property color tint: list.settings.projectColours[colour]
            readonly property color ink: current ? list.settings.colours.onProject : list.settings.colours.text

            width: ListView.view.width
            height: list.unit * 2
            color: current ? tint : "transparent"
            border { width: list.carried === index ? 2 : 0; color: list.settings.colours.text }
            Accessible.role: Accessible.ListItem
            Accessible.name: [project ? qsTr("Project %1").arg(name) : name, state, collapsed ? qsTr("collapsed") : ""].filter(Boolean).join(", ")
            Accessible.selected: current
            Accessible.onPressAction: list.workspace.selectRow(index)

            Rectangle {
                id: block
                visible: row.project
                x: list.unit * (list.compact ? 0.6 : 0.7)
                anchors.verticalCenter: parent.verticalCenter
                width: list.compact ? row.width - 2 * x : list.unit * 0.55
                height: list.unit * (list.compact ? 1.5 : 1.25)
                radius: list.unit * (list.compact ? 0.3 : 0.12)
                color: row.current ? row.ink : row.tint
                Text {
                    visible: list.compact
                    anchors.centerIn: parent
                    text: Array.from(row.name)[0]?.toUpperCase() ?? ""
                    textFormat: Text.PlainText
                    color: row.current ? row.tint : list.settings.colours.onProject
                    font { pixelSize: list.unit; weight: Font.Bold }
                }
            }
            Icon {
                visible: !row.project
                x: list.unit * (list.compact ? 0.7 : 1.6)
                anchors.verticalCenter: parent.verticalCenter
                width: list.unit * 1.15
                height: width
                name: row.icon
                colour: row.ink
            }
            Text {
                visible: !list.compact
                anchors { left: parent.left; right: status.left; verticalCenter: parent.verticalCenter }
                anchors.leftMargin: list.unit * (row.project ? 1.75 : 3.25)
                anchors.rightMargin: list.unit * 0.4
                text: row.name
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: row.ink
                font.pixelSize: list.unit
                font.weight: row.project || row.current ? Font.DemiBold : Font.Normal
            }
            // What happened there, or in a compact list a dot for it. Otherwise
            // a compact list shows the number that opens the terminal.
            Text {
                id: status
                visible: !(list.compact && row.project)
                anchors { right: parent.right; rightMargin: list.unit * (row.project ? 2 : 0.7); verticalCenter: parent.verticalCenter }
                text: row.project ? row.state || row.count : list.compact ? (row.state ? "●" : row.number < 10 ? row.number : "") : row.state
                color: row.project && !row.current ? list.settings.colours.soft : row.ink
                font.pixelSize: list.unit * (row.project || list.compact ? 1 : 0.85)
            }
            Icon {
                id: arrow
                visible: row.project && !list.compact && row.count > 0
                anchors { right: parent.right; rightMargin: list.unit * 0.6; verticalCenter: parent.verticalCenter }
                width: list.unit
                height: width
                name: row.collapsed ? "collapsed" : "expanded"
                colour: row.ink
                TapHandler {
                    margin: list.unit * 0.5
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: Qt.callLater(list.workspace.toggleProject, row.index)
                }
            }
            HoverHandler { id: pointer }
            ToolTip {
                visible: list.compact && pointer.hovered
                delay: 400
                x: row.width + list.unit * 0.4
                y: (row.height - height) / 2
                padding: list.unit * 0.5
                contentItem: Text {
                    text: row.state ? row.name + " · " + row.state : row.name
                    textFormat: Text.PlainText
                    color: list.settings.colours.text
                    font.pixelSize: list.unit
                }
                background: Rectangle {
                    color: list.settings.colours.raised
                    border { width: 2; color: list.settings.colours.line }
                    radius: list.unit * 0.3
                }
            }
            DragHandler {
                target: null
                grabPermissions: PointerHandler.CanTakeOverFromAnything
                onActiveChanged: {
                    if (active) {
                        list.carried = row.index;
                    } else if (list.carried >= 0) {
                        // Moving a row replaces all of them, this one included.
                        Qt.callLater(list.workspace.dragRow, list.carried, landingRow());
                        list.carried = list.landing = -1;
                    }
                }
                onCentroidChanged: {
                    if (active)
                        list.landing = list.workspace.dropRow(list.carried, landingRow());
                }
                function landingRow() {
                    const y = view.contentItem.mapFromItem(null, centroid.scenePosition).y;
                    return Math.max(0, Math.min(view.count, Math.round(y / row.height)));
                }
            }
            TapHandler {
                onTapped: {
                    list.workspace.selectRow(row.index);
                    list.chosen();
                }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: at => list.menuWanted(row.kind, row.index, at.scenePosition)
            }
        }
        Rectangle {
            parent: view.contentItem
            visible: list.landing >= 0
            y: list.landing * list.unit * 2 - height / 2
            z: 1
            width: view.width
            height: Math.max(4, list.unit * 0.25)
            color: list.settings.colours.text
        }
    }
    Rectangle {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: edge.hovered || drag.active ? 4 : 2
        color: edge.hovered || drag.active ? list.settings.colours.text : list.settings.colours.line
    }
    Item {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: list.unit * 0.5
        HoverHandler {
            id: edge
            cursorShape: Qt.SplitHCursor
        }
        DragHandler {
            id: drag
            target: null
            yAxis.enabled: false
            cursorShape: Qt.SplitHCursor
            onCentroidChanged: {
                if (active)
                    list.dragged = Math.max(0, centroid.scenePosition.x);
            }
            onActiveChanged: {
                if (active || list.dragged < 0)
                    return;
                list.settings.projectWidth = list.dragged / list.unit;
                list.dragged = -1;
            }
        }
        TapHandler { onDoubleTapped: list.settings.resetProjectWidth() }
    }
}
