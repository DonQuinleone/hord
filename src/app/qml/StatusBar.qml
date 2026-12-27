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
    signal menuWanted(point at)

    // Messages still appear in the corner when the bar is hidden.
    readonly property bool shown: settings.showStatusBar
    readonly property bool noting: detail.text || note.text
    // What the rest of the window leaves free for it.
    readonly property real room: shown ? height : 0
    readonly property real margin: unit * 0.7
    readonly property real gap: unit * 1.4
    visible: shown || noting
    height: unit * 2.1
    width: shown ? parent.width : notes.width + 2 * margin
    color: shown ? settings.glass.panel : settings.colours.panel
    border { width: shown ? 0 : 2; color: settings.colours.line }
    Accessible.role: Accessible.StatusBar
    Accessible.name: spoken.concat(detail.text, message).filter(Boolean).join(", ")
    readonly property var spoken: parts.ids.map((id, index) => id === "terminal" ? [workspace.projectName, workspace.current?.name].filter(Boolean).join(", ") : parts.values[index]?.spoken)

    // Each part gets its width in turn, and one that no longer fits is left out.
    // The first is cut short instead. Shortcuts take what remains.
    readonly property var widths: {
        let left = width - 2 * margin - (noting ? notes.width + gap : 0);
        const all = [];
        let first = true;
        for (let i = 0; i < repeater.count; ++i) {
            const wanted = ["hints", "space"].includes(parts.ids[i]) ? 0 : repeater.itemAt(i)?.item?.implicitWidth ?? 0;
            const given = first ? Math.max(0, Math.min(wanted, left)) : wanted <= left ? wanted : 0;
            if (given) {
                left -= given + gap;
                first = false;
            }
            all.push(given);
        }
        return { all: all, left: left + gap };
    }
    readonly property var places: {
        const spaces = parts.ids.filter(id => id === "space").length;
        const hints = repeater.itemAt(parts.ids.indexOf("hints"))?.item?.implicitWidth ?? 0;
        const spare = Math.max(0, widths.left - (hints ? hints + gap : 0));
        let x = margin, seen = 0, noteAt = width - margin - notes.width;
        const all = [];
        for (let i = 0; i < widths.all.length; ++i) {
            const given = parts.ids[i] === "hints" ? hints : widths.all[i];
            all.push(x);
            x += given ? given + gap : 0;
            if (parts.ids[i] !== "space")
                continue;
            x += spare / spaces;
            if (++seen === spaces && noting) {
                noteAt = x;
                x += notes.width + gap;
            }
        }
        return { all: all, notes: noteAt };
    }

    Parts {
        id: parts
        settings: bar.settings
        workspace: bar.workspace
    }
    Rectangle {
        visible: bar.shown
        width: parent.width
        height: 2
        color: bar.settings.colours.line
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: at => bar.menuWanted(at.scenePosition)
    }

    component Label: Text {
        anchors.verticalCenter: parent?.verticalCenter
        textFormat: Text.PlainText
        color: bar.settings.colours.text
        font.pixelSize: bar.unit
        Accessible.ignored: true
    }
    Component {
        id: terminalPart
        Row {
            spacing: bar.unit * 0.5
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: bar.unit * 0.55
                height: bar.unit * 1.25
                radius: bar.unit * 0.12
                color: bar.settings.projectColours[bar.workspace.projectColour]
            }
            Label { text: bar.workspace.projectName; font.weight: Font.DemiBold }
            Item { width: bar.unit * 0.3; height: 1 }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: bar.workspace.current !== null
                width: bar.unit * 1.15
                height: width
                name: bar.workspace.current?.icon ?? ""
                colour: bar.settings.colours.text
            }
            Label { text: bar.workspace.current?.name ?? "" }
        }
    }
    Component {
        id: textPart
        Row {
            readonly property var value: parts.values[parent?.index ?? -1] ?? {}
            spacing: bar.unit * 0.4
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: name && parent.value.text
                width: bar.unit * 1.1
                height: width
                name: parent.value.icon ?? ""
                colour: bar.settings.colours.text
            }
            Label { visible: text; text: parent.value.text ?? ""; width: Math.min(implicitWidth, bar.unit * 24); elide: Text.ElideMiddle }
        }
    }
    Component {
        id: hintsPart
        Row {
            id: hints
            spacing: bar.gap
            // In the order they are shown, with the most useful given room first.
            readonly property var fitting: {
                let left = bar.noting ? 0 : bar.widths.left;
                const fits = [];
                for (const i of [2, 0, 1]) {
                    const wanted = texts.itemAt(i)?.implicitWidth ?? 0;
                    if (!wanted || wanted > left)
                        continue;
                    fits.push(i);
                    left -= wanted + bar.gap;
                }
                return fits;
            }
            Repeater {
                id: texts
                model: ["search", "previous-command", "shortcuts"]
                Label {
                    id: hint
                    required property string modelData
                    required property int index
                    readonly property string keys: (bar.settings.shortcuts.find(row => row.id === modelData) ?? {}).keys ?? ""
                    visible: hints.fitting.includes(index)
                    text: keys && bar.settings.label(modelData) + "  " + keys
                    color: bar.settings.colours.soft
                    Accessible.ignored: false
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: bar.chosen(modelData)
                    TapHandler { onTapped: bar.chosen(hint.modelData) }
                }
            }
        }
    }
    Repeater {
        id: repeater
        model: parts.ids
        Loader {
            required property string modelData
            required property int index
            x: bar.places.all[index] ?? 0
            width: modelData === "hints" ? implicitWidth : bar.widths.all[index] ?? 0
            height: bar.height
            visible: width > 0
            clip: true
            sourceComponent: modelData === "terminal" ? terminalPart : modelData === "hints" ? hintsPart : modelData === "space" ? null : textPart
        }
    }
    Row {
        id: notes
        x: bar.shown ? bar.places.notes : bar.margin
        height: parent.height
        spacing: bar.unit * 1.1
        Label {
            id: detail
            text: {
                const t = bar.terminal;
                if (t?.first >= 0)
                    return t.first === t.last ? qsTr("Command %1 of %2").arg(t.first + 1).arg(t.commandCount)
                                              : qsTr("Commands %1 to %2 of %3").arg(t.first + 1).arg(t.last + 1).arg(t.commandCount);
                if (t?.commandMode)
                    return qsTr("Command mode");
                const state = bar.shown ? bar.workspace.current?.state : "";
                if (state === qsTr("Waiting"))
                    return qsTr("Waiting for you");
                return state || (t?.scrolledBack ? qsTr("Scrolled back") : "");
            }
            font.weight: Font.DemiBold
        }
        Label {
            id: note
            visible: text
            text: bar.message
            onTextChanged: arrival.restart()
            NumberAnimation on opacity { id: arrival; from: 0; to: 1; duration: bar.settings.motion }
            width: Math.min(implicitWidth, bar.parent.width - 2 * bar.margin - (detail.text ? detail.width + notes.spacing : 0))
            elide: Text.ElideRight
        }
    }
}
