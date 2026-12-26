import QtQuick
import Hord

Item {
    id: page
    required property Settings settings
    required property real unit
    property string chosen
    property bool recording
    property string message
    readonly property var rows: {
        const words = filter.text.toLowerCase().split(" ").filter(Boolean);
        return settings.shortcuts.filter(row => words.every(word => (row.label + " " + row.keys + " " + row.commandKeys).toLowerCase().includes(word)));
    }
    readonly property var current: rows.find(row => row.id === chosen) ?? rows[0]

    onRowsChanged: Qt.callLater(show)
    function show() {
        list.currentIndex = Math.max(0, rows.findIndex(row => row.id === chosen));
        list.positionViewAtIndex(list.currentIndex, ListView.Contain);
    }
    function step(by) {
        const next = Math.min(rows.length - 1, Math.max(0, list.currentIndex + by));
        if (rows[next])
            chosen = rows[next].id;
        message = "";
        show();
    }
    function record() {
        if (!current)
            return;
        chosen = current.id;
        recording = true;
        message = "";
        recorder.forceActiveFocus();
    }
    function stop(text) {
        recording = false;
        message = text;
        filter.forceActiveFocus();
    }
    function focusFirst() { filter.forceActiveFocus(); }

    Field {
        id: filter
        settings: page.settings
        unit: page.unit
        width: parent.width
        placeholderText: qsTr("Find a shortcut")
        Accessible.description: page.current ? page.describe(page.current) : ""
        onTextEdited: { page.chosen = ""; page.message = ""; }
        onAccepted: page.record()
        Keys.onDownPressed: page.step(1)
        Keys.onUpPressed: page.step(-1)
        Keys.onPressed: event => {
            if (event.key !== Qt.Key_PageDown && event.key !== Qt.Key_PageUp)
                return;
            page.step(event.key === Qt.Key_PageDown ? 8 : -8);
            event.accepted = true;
        }
    }
    function describe(row) {
        return [row.label, row.keys || qsTr("no shortcut"), row.commandKeys ? qsTr("%1 in command mode").arg(row.commandKeys) : ""].filter(Boolean).join(", ");
    }

    component Cell: Text {
        anchors.verticalCenter: parent?.verticalCenter
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pixelSize: page.unit
    }
    // With large text, the shortcuts go on a line of their own.
    readonly property bool narrow: width < unit * 28
    readonly property real keysAt: narrow ? unit * 0.6 : width * 0.5
    readonly property real commandKeysAt: width * (narrow ? 0.5 : 0.72)
    Item {
        id: headings
        anchors { top: filter.bottom; topMargin: page.unit * 0.8 }
        width: parent.width
        height: page.unit * 1.6
        Cell { visible: !page.narrow; x: page.unit * 0.6; text: qsTr("Action"); color: page.settings.colours.soft }
        Cell { x: page.keysAt; text: qsTr("Any time"); color: page.settings.colours.soft }
        Cell { x: page.commandKeysAt; width: parent.width - x; text: qsTr("Command mode"); color: page.settings.colours.soft }
    }
    ListView {
        id: list
        anchors { top: headings.bottom; bottom: actions.top; bottomMargin: page.unit * 0.8 }
        width: parent.width
        clip: true
        model: page.rows
        highlightMoveDuration: 0
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Keyboard shortcuts")
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property bool current: ListView.isCurrentItem
            readonly property color ink: current ? page.settings.colours.ground : page.settings.colours.text
            width: ListView.view.width
            height: page.unit * (page.narrow ? 3.5 : 2)
            color: current ? page.settings.colours.text : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: page.describe(modelData)
            Accessible.selected: current
            Cell {
                x: page.unit * 0.6
                anchors.verticalCenterOffset: page.narrow ? -page.unit * 0.75 : 0
                width: (page.narrow ? row.width : page.keysAt) - x - page.unit * 0.5
                text: row.modelData.label
                color: row.ink
                font.weight: page.narrow ? Font.DemiBold : Font.Normal
            }
            Cell {
                x: page.keysAt
                anchors.verticalCenterOffset: page.narrow ? page.unit * 0.75 : 0
                width: page.commandKeysAt - x - page.unit * 0.5
                text: page.recording && row.current ? qsTr("Press keys") : row.modelData.keys
                color: row.ink
                font.weight: row.modelData.changed || (page.recording && row.current) ? Font.Bold : Font.Normal
            }
            Cell { x: page.commandKeysAt; anchors.verticalCenterOffset: page.narrow ? page.unit * 0.75 : 0; width: row.width - x; text: row.modelData.commandKeys; color: row.ink }
            TapHandler {
                onTapped: { page.chosen = row.modelData.id; page.show(); filter.forceActiveFocus(); }
                onDoubleTapped: page.record()
            }
        }
    }
    Item {
        id: recorder
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Press keys for %1").arg(page.current?.label ?? "")
        // Without this, a menu would act on the keys instead.
        Keys.onShortcutOverride: event => event.accepted = true
        onActiveFocusChanged: {
            if (!activeFocus)
                page.recording = false;
        }
        Keys.onPressed: event => {
            event.accepted = true;
            if ([Qt.Key_Shift, Qt.Key_Control, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr, Qt.Key_CapsLock].includes(event.key))
                return;
            if (event.key === Qt.Key_Escape)
                return page.stop("");
            const before = page.settings.setShortcut(page.chosen, event.key, event.modifiers);
            if (before === "refused")
                page.message = Qt.platform.os === "osx" ? qsTr("Add ⌘, ⌃ or ⌥") : qsTr("Add Ctrl or Alt");
            else
                page.stop(before ? qsTr("Taken from %1").arg(before) : "");
        }
    }
    Flow {
        id: actions
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        spacing: page.unit * 0.6
        PushButton {
            settings: page.settings
            unit: page.unit
            text: qsTr("Change")
            enabled: page.current !== undefined
            onClicked: page.record()
        }
        PushButton {
            settings: page.settings
            unit: page.unit
            text: qsTr("Remove")
            enabled: Boolean(page.current?.keys)
            onClicked: { page.chosen = page.current.id; page.settings.removeShortcut(page.chosen); }
        }
        PushButton {
            settings: page.settings
            unit: page.unit
            text: qsTr("Reset")
            enabled: page.current !== undefined
            onClicked: { page.chosen = page.current.id; page.settings.resetShortcut(page.chosen); }
        }
        Text {
            height: page.unit * 2
            verticalAlignment: Text.AlignVCenter
            text: page.message
            color: page.settings.colours.text
            font { pixelSize: page.unit; weight: Font.DemiBold }
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
    }
}
