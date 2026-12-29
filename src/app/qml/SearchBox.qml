import QtQuick
import Hord

FocusScope {
    id: box
    required property Settings settings
    required property Switcher switcher
    required property real unit
    // When set, the box asks for this text instead of searching.
    property string prompt
    property string title
    signal closed()
    signal answered(string text)

    function appear() {
        visible = true;
        arrival.restart();
        field.forceActiveFocus();
    }
    function search(choice, commands) {
        prompt = "";
        title = qsTr(titles[choice]);
        switcher.open(choice, commands);
        field.text = "";
        appear();
    }
    function ask(label, value) {
        prompt = label;
        title = label;
        field.text = value;
        field.selectAll();
        appear();
    }
    function close() {
        visible = false;
        switcher.close();
        closed();
    }
    readonly property var titles: ({
        "": QT_TR_NOOP("Search"),
        "commands": QT_TR_NOOP("Commands"),
        "links": QT_TR_NOOP("Links"),
        "hosts": QT_TR_NOOP("Connect to remote"),
        "marked-hosts": QT_TR_NOOP("Mark commands on"),
        "font": QT_TR_NOOP("Font"),
        "dark-theme": QT_TR_NOOP("Dark theme"),
        "light-theme": QT_TR_NOOP("Light theme"),
        "paste": QT_TR_NOOP("Paste and run"),
        "theme": QT_TR_NOOP("Theme"),
        "keymap": QT_TR_NOOP("Shortcut set"),
        "move-terminal": QT_TR_NOOP("Move terminal to project"),
        "keep-running": QT_TR_NOOP("Terminals"),
        "project-colour": QT_TR_NOOP("Project colour")
    })
    function accept(index) {
        if (prompt) {
            const text = field.text;
            close();
            answered(text);
        } else if (index >= 0 && index < results.count) {
            close();
            switcher.activate(index);
        }
    }

    readonly property real rowHeight: unit * 2.05

    visible: false

    MouseArea {
        anchors.fill: parent
        onClicked: box.close()
    }
    ParallelAnimation {
        id: arrival
        NumberAnimation { target: panel; property: "opacity"; from: 0; to: 1; duration: box.settings.motion }
        NumberAnimation { target: drop; property: "y"; from: -box.unit; to: 0; duration: box.settings.motion; easing.type: Easing.OutCubic }
    }
    Rectangle {
        id: panel
        transform: Translate { id: drop }
        anchors.horizontalCenter: parent.horizontalCenter
        y: box.unit * 1.4
        width: Math.min(parent.width * 0.84, box.unit * 52)
        readonly property real room: parent.height - 2 * y
        // The list only guesses how high it is while some of it is out of sight.
        height: box.prompt || !results.count ? field.height + 4
            : results.count * box.rowHeight > room ? room
            : Math.min(field.height + results.contentHeight + results.anchors.bottomMargin + 4, room)
        color: box.settings.colours.raised
        border { width: 2; color: box.settings.colours.line }
        radius: box.unit * 0.5
        clip: true

        TextInput {
            id: field
            x: box.unit * 0.9
            width: parent.width - 2 * x
            height: box.unit * 2.9
            verticalAlignment: TextInput.AlignVCenter
            color: box.settings.colours.text
            selectionColor: box.settings.colours.text
            selectedTextColor: box.settings.colours.ground
            font.pixelSize: box.unit * 1.4
            clip: true
            focus: true
            onTextEdited: {
                if (!box.prompt)
                    box.switcher.query = text;
            }
            Accessible.role: Accessible.EditableText
            Accessible.name: box.title
            Accessible.description: !box.prompt && results.currentItem ? results.currentItem.Accessible.name : ""
            cursorDelegate: Rectangle {
                width: box.unit * 0.12
                color: box.settings.colours.text
            }

            // macOS reports its Control key as Meta.
            readonly property int control: Qt.platform.os === "osx" ? Qt.MetaModifier : Qt.ControlModifier
            Keys.onPressed: event => {
                const held = event.modifiers & control;
                if (event.key === Qt.Key_Escape || (held && event.key === Qt.Key_C))
                    box.close();
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    box.accept(box.switcher.current);
                else if (event.key === Qt.Key_Down || (held && (event.key === Qt.Key_N || event.key === Qt.Key_J)))
                    box.switcher.step(1);
                else if (event.key === Qt.Key_Up || (held && (event.key === Qt.Key_P || event.key === Qt.Key_K)))
                    box.switcher.step(-1);
                else if (event.key === Qt.Key_PageDown)
                    box.switcher.step(8);
                else if (event.key === Qt.Key_PageUp)
                    box.switcher.step(-8);
                else
                    return;
                event.accepted = true;
            }
            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: !field.text
                text: box.title
                color: box.settings.colours.soft
                font: field.font
                Accessible.ignored: true
            }
        }
        Rectangle {
            visible: !box.prompt
            y: field.height
            width: parent.width
            height: 2
            color: box.settings.colours.line
        }
        ListView {
            id: results
            visible: !box.prompt
            anchors { left: parent.left; right: parent.right; top: field.bottom; bottom: parent.bottom; margins: 2; bottomMargin: box.unit * 0.5 }
            model: box.switcher
            clip: true
            Connections {
                target: box.switcher
                function onCurrentChanged() { results.currentIndex = box.switcher.current; }
            }
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            Accessible.role: Accessible.List
            Accessible.name: box.title

            section.property: "section"
            section.delegate: Text {
                required property string section
                visible: section
                height: section ? implicitHeight : 0
                leftPadding: box.unit * 0.9
                topPadding: box.unit * 0.4
                bottomPadding: box.unit * 0.1
                text: section
                color: box.settings.colours.soft
                font.pixelSize: box.unit * 0.85
            }
            delegate: Rectangle {
                id: row
                required property int index
                required property string name
                required property string icon
                required property string meta
                required property int colour
                readonly property bool current: ListView.isCurrentItem
                readonly property color ink: current ? box.settings.colours.ground : box.settings.colours.text

                width: ListView.view.width
                height: box.rowHeight
                color: current ? box.settings.colours.text : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: meta ? name + ", " + meta : name
                Accessible.selected: current

                Icon {
                    id: symbol
                    visible: row.icon
                    x: box.unit * 0.9
                    anchors.verticalCenter: parent.verticalCenter
                    width: box.unit * 1.15
                    height: width
                    name: row.icon
                    colour: row.ink
                }
                Rectangle {
                    id: swatch
                    visible: !row.icon && row.colour >= 0
                    x: box.unit * 1.2
                    anchors.verticalCenter: parent.verticalCenter
                    width: box.unit * 0.55
                    height: box.unit * 1.25
                    radius: box.unit * 0.12
                    color: row.colour >= 0 ? box.settings.projectColours[row.colour] : "transparent"
                }
                Text {
                    id: label
                    anchors { left: parent.left; right: detail.left; verticalCenter: parent.verticalCenter }
                    anchors.leftMargin: box.unit * (symbol.visible || swatch.visible ? 2.65 : 0.9)
                    anchors.rightMargin: box.unit * 0.6
                    text: row.name
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.ink
                    font.pixelSize: box.unit
                    font.weight: row.current ? Font.DemiBold : Font.Normal
                }
                Text {
                    id: detail
                    anchors { right: parent.right; rightMargin: box.unit * 0.9; verticalCenter: parent.verticalCenter }
                    width: Math.min(implicitWidth, Math.max(0, row.width - label.anchors.leftMargin - label.implicitWidth - box.unit * 1.5))
                    text: row.meta
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.current ? row.ink : box.settings.colours.soft
                    font.pixelSize: box.unit
                }
                TapHandler { onTapped: box.accept(row.index) }
            }
        }
    }
}
