import QtQuick
import Hord

// Says how to close or quit, and fills as the keys are held.
Rectangle {
    id: box
    required property Hold hold
    required property Settings settings
    required property Workspace workspace
    required property real unit
    readonly property string keys: (settings.shortcuts.find(row => row.id === hold.action) ?? {}).keys ?? ""
    readonly property string wanted: {
        if (!hold.action)
            return "";
        if (hold.action === "quit")
            return hold.twice ? qsTr("Press %1 twice to quit").arg(keys) : qsTr("Hold %1 to quit").arg(keys);
        const terminal = hold.action === "close-terminal" ? workspace.current : null;
        const name = terminal ? terminal.name : workspace.projectName;
        return hold.twice ? qsTr("Press %1 twice to close %2").arg(keys).arg(name) : qsTr("Hold %1 to close %2").arg(keys).arg(name);
    }
    onWantedChanged: {
        if (!wanted)
            return;
        Accessible.announce(wanted, Accessible.Assertive);
        arrival.restart();
    }

    ParallelAnimation {
        id: arrival
        NumberAnimation { target: box; property: "opacity"; from: 0; to: 1; duration: box.settings.motion }
        NumberAnimation { target: box; property: "scale"; from: 0.9; to: 1; duration: box.settings.motion; easing.type: Easing.OutCubic }
    }
    visible: wanted
    implicitWidth: label.implicitWidth + unit * 4
    implicitHeight: label.height + unit * (hold.twice ? 2.2 : 3.6)
    radius: unit * 0.4
    color: settings.colours.raised
    border { width: 2; color: settings.colours.text }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: wanted

    Text {
        id: label
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: box.unit * 2; topMargin: box.unit * 1.1 }
        text: box.wanted
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        color: box.settings.colours.text
        font { pixelSize: box.unit * 1.4; weight: Font.DemiBold }
    }
    Rectangle {
        id: track
        visible: !box.hold.twice
        anchors { left: label.left; right: label.right; bottom: parent.bottom; bottomMargin: box.unit * 1.1 }
        height: box.unit * 0.5
        radius: height / 2
        color: box.settings.colours.line
        Rectangle {
            id: fill
            height: parent.height
            radius: parent.radius
            color: box.settings.colours.text
            NumberAnimation on width {
                running: box.hold.holding
                from: 0
                to: track.width
                duration: box.hold.time
                onStopped: fill.width = 0
            }
        }
    }
}
