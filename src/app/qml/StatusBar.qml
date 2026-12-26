import QtQuick
import Hord

Rectangle {
    id: bar
    required property Settings settings
    required property Workspace workspace
    required property TerminalView terminal
    required property real unit
    property string message
    signal chosen(string id)

    height: unit * 2.1
    color: settings.colours.panel
    Accessible.role: Accessible.StatusBar
    Accessible.name: [project.text, name.text, detail.text, bar.message].filter(Boolean).join(", ")

    Rectangle {
        width: parent.width
        height: 2
        color: bar.settings.colours.line
    }
    Row {
        id: where
        x: bar.unit * 0.7
        width: end.x - x - bar.unit
        height: parent.height
        clip: true
        spacing: bar.unit * 0.5
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: bar.unit * 0.55
            height: bar.unit * 1.25
            radius: bar.unit * 0.12
            color: bar.settings.projectColours[bar.workspace.projectColour]
        }
        Text {
            id: project
            anchors.verticalCenter: parent.verticalCenter
            text: bar.workspace.projectName
            textFormat: Text.PlainText
            color: bar.settings.colours.text
            font { pixelSize: bar.unit; weight: Font.DemiBold }
        }
        Item { width: bar.unit * 0.3; height: 1 }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.workspace.current !== null
            width: bar.unit * 1.15
            height: width
            name: bar.workspace.current?.icon ?? ""
            colour: bar.settings.colours.text
        }
        Text {
            id: name
            anchors.verticalCenter: parent.verticalCenter
            text: bar.workspace.current?.name ?? ""
            textFormat: Text.PlainText
            color: bar.settings.colours.text
            font.pixelSize: bar.unit
        }
    }
    Row {
        id: end
        anchors { right: parent.right; rightMargin: bar.unit * 0.7 }
        height: parent.height
        spacing: bar.unit * 1.1
        Text {
            id: detail
            anchors.verticalCenter: parent.verticalCenter
            text: {
                const t = bar.terminal;
                if (t.first >= 0)
                    return t.first === t.last ? qsTr("Command %1 of %2").arg(t.first + 1).arg(t.commandCount)
                                              : qsTr("Commands %1 to %2 of %3").arg(t.first + 1).arg(t.last + 1).arg(t.commandCount);
                if (t.commandMode)
                    return qsTr("Command mode");
                const state = bar.workspace.current?.state;
                if (state === qsTr("Waiting"))
                    return qsTr("Waiting for you");
                return state || (t.scrolledBack ? qsTr("Scrolled back") : "");
            }
            color: bar.settings.colours.text
            font { pixelSize: bar.unit; weight: Font.DemiBold }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: text
            text: bar.message
            textFormat: Text.PlainText
            color: bar.settings.colours.text
            font.pixelSize: bar.unit
        }
        Repeater {
            model: ["search", "previous-command", "shortcuts"]
            Text {
                id: hint
                required property string modelData
                required property int index
                readonly property string keys: (bar.settings.shortcuts.find(row => row.id === modelData) ?? {}).keys ?? ""
                anchors.verticalCenter: parent.verticalCenter
                visible: keys && !detail.text && !bar.message && bar.width > bar.unit * [48, 64, 34][index]
                text: bar.settings.label(modelData) + "  " + keys
                color: bar.settings.colours.soft
                font.pixelSize: bar.unit
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: bar.chosen(modelData)
                TapHandler { onTapped: bar.chosen(hint.modelData) }
            }
        }
    }
}
