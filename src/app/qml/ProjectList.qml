import QtQuick
import Hord

Rectangle {
    id: list
    required property Settings settings
    required property Workspace workspace
    required property real unit
    signal chosen()

    color: settings.colours.panel

    ListView {
        anchors.fill: parent
        anchors.topMargin: list.unit * 0.6
        model: list.workspace
        clip: true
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
            required property bool current
            readonly property bool project: kind === "project"
            readonly property color tint: list.settings.projectColours[colour]
            readonly property color ink: current ? list.settings.colours.onProject : list.settings.colours.text

            width: ListView.view.width
            height: list.unit * 2
            color: current ? tint : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: project ? qsTr("Project %1").arg(name) : state ? name + ", " + state : name
            Accessible.selected: current
            Accessible.onPressAction: list.workspace.selectRow(index)

            Rectangle {
                visible: row.project
                x: list.unit * 0.7
                anchors.verticalCenter: parent.verticalCenter
                width: list.unit * 0.55
                height: list.unit * 1.25
                radius: list.unit * 0.12
                color: row.current ? row.ink : row.tint
            }
            Icon {
                visible: !row.project
                x: list.unit * 1.6
                anchors.verticalCenter: parent.verticalCenter
                width: list.unit * 1.15
                height: width
                name: row.icon
                colour: row.ink
            }
            Text {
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
            Text {
                id: status
                anchors { right: parent.right; rightMargin: list.unit * 0.7; verticalCenter: parent.verticalCenter }
                text: row.project ? row.count : row.state
                color: row.project && !row.current ? list.settings.colours.soft : row.ink
                font.pixelSize: list.unit * (row.project ? 1 : 0.85)
            }
            TapHandler {
                onTapped: {
                    list.workspace.selectRow(row.index);
                    list.chosen();
                }
            }
        }
    }
    Rectangle {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: 2
        color: list.settings.colours.line
    }
}
