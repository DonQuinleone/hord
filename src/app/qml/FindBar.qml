pragma ComponentBehavior: Bound
import QtQuick
import Hord

// Finds text in the terminal it is over.
FocusScope {
    id: bar
    required property TerminalView terminal
    required property Settings settings
    required property real unit
    property bool matchCase

    function open() {
        visible = true;
        arrival.restart();
        field.forceActiveFocus();
        field.selectAll();
        terminal.find(field.text, matchCase);
    }
    function close() {
        visible = false;
        terminal.endFind();
        terminal.forceActiveFocus();
    }

    visible: false
    anchors { top: parent.top; right: parent.right; margins: unit * 0.8 }
    width: panel.width
    height: panel.height
    // Keys the field does not take must not reach the program.
    Keys.onPressed: event => event.accepted = true
    Keys.onReleased: event => event.accepted = true

    ParallelAnimation {
        id: arrival
        NumberAnimation { target: panel; property: "opacity"; from: 0; to: 1; duration: bar.settings.motion }
        NumberAnimation { target: drop; property: "y"; from: -bar.unit; to: 0; duration: bar.settings.motion; easing.type: Easing.OutCubic }
    }

    component Toggle: Rectangle {
        id: toggle
        property string symbol
        property string label
        property bool chosen
        signal tapped()
        readonly property color ink: toggle.chosen ? bar.settings.colours.ground : bar.settings.colours.text
        anchors.verticalCenter: parent.verticalCenter
        width: bar.unit * 1.9
        height: width
        radius: bar.unit * 0.3
        color: toggle.chosen ? bar.settings.colours.text : hover.hovered ? bar.settings.colours.line : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.checkable: !toggle.symbol
        Accessible.checked: toggle.chosen
        Accessible.onPressAction: toggle.tapped()
        Icon {
            visible: toggle.symbol
            anchors.centerIn: parent
            width: bar.unit * 1.1
            height: width
            name: toggle.symbol
            colour: toggle.ink
        }
        Text {
            visible: !toggle.symbol
            anchors.centerIn: parent
            text: "Aa"
            color: toggle.ink
            font { pixelSize: bar.unit; weight: Font.DemiBold }
        }
        HoverHandler { id: hover }
        TapHandler { onTapped: toggle.tapped() }
    }

    Rectangle {
        id: panel
        transform: Translate { id: drop }
        width: row.width + bar.unit * 0.8
        height: bar.unit * 2.6
        color: bar.settings.colours.raised
        border { width: 2; color: bar.settings.colours.line }
        radius: bar.unit * 0.5

        // Clicks here are not for the terminal.
        MouseArea {
            anchors.fill: parent
            onPressed: field.forceActiveFocus()
        }
        Row {
            id: row
            x: bar.unit * 0.4
            height: parent.height
            spacing: bar.unit * 0.25

            TextInput {
                id: field
                objectName: "find"
                width: bar.unit * 14
                height: parent.height
                leftPadding: bar.unit * 0.5
                verticalAlignment: TextInput.AlignVCenter
                color: bar.settings.colours.text
                selectionColor: bar.settings.colours.text
                selectedTextColor: bar.settings.colours.ground
                font.pixelSize: bar.unit
                clip: true
                focus: true
                onTextEdited: bar.terminal.find(text, bar.matchCase)
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Find")
                Accessible.description: count.text
                cursorDelegate: Rectangle {
                    width: bar.unit * 0.1
                    color: bar.settings.colours.text
                }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Escape)
                        bar.close();
                    else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                        bar.terminal.findOlder(!(event.modifiers & Qt.ShiftModifier));
                    else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                        bar.terminal.findStep(event.key === Qt.Key_Down ? 1 : -1);
                    else
                        return;
                    event.accepted = true;
                }
                Text {
                    anchors.fill: parent
                    leftPadding: parent.leftPadding
                    verticalAlignment: Text.AlignVCenter
                    visible: !field.text
                    text: qsTr("Find")
                    color: bar.settings.colours.soft
                    font: field.font
                    Accessible.ignored: true
                }
            }
            Text {
                id: count
                objectName: "count"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(implicitWidth, bar.unit * 4.5)
                horizontalAlignment: Text.AlignRight
                rightPadding: bar.unit * 0.4
                text: bar.terminal.matchCount ? qsTr("%1 of %2").arg(bar.terminal.match).arg(bar.terminal.matchCount)
                    : field.text ? qsTr("None") : ""
                color: bar.settings.colours.soft
                font.pixelSize: bar.unit * 0.9
            }
            Toggle {
                objectName: "case"
                label: qsTr("Match case")
                chosen: bar.matchCase
                onTapped: {
                    bar.matchCase = !bar.matchCase;
                    bar.terminal.find(field.text, bar.matchCase);
                }
            }
            Toggle {
                symbol: "up"
                label: qsTr("Previous match")
                onTapped: bar.terminal.findStep(-1)
            }
            Toggle {
                symbol: "expanded"
                label: qsTr("Next match")
                onTapped: bar.terminal.findStep(1)
            }
            Toggle {
                symbol: "failed"
                label: qsTr("Close")
                onTapped: bar.close()
            }
        }
    }
}
