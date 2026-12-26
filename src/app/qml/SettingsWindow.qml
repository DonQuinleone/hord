import QtQuick
import Hord

Window {
    id: window
    required property Settings settings
    required property Workspace workspace
    required property Switcher switcher
    required property real unit
    signal fileWanted()

    property int section: 0
    readonly property var sections: [qsTr("Appearance"), qsTr("Keyboard"), qsTr("Shortcuts"), qsTr("Terminals"), qsTr("Hosts"), qsTr("AI tools")]
    readonly property var pages: [appearance, keyboard, shortcuts, terminals, hosts, tools]

    title: qsTr("Settings")
    width: Math.min(unit * 58, Screen.desktopAvailableWidth * 0.9)
    height: Math.min(unit * 38, Screen.desktopAvailableHeight * 0.9)
    color: settings.colours.ground
    transientParent: null

    function open(at) {
        section = at;
        show();
        raise();
        requestActivate();
        if (at === 2)
            page.item.focusFirst();
        else
            list.forceActiveFocus();
    }
    onActiveFocusItemChanged: {
        const item = activeFocusItem;
        if (!item || section === 2)
            return;
        for (let up = item.parent; up; up = up.parent) {
            if (up !== page)
                continue;
            const y = item.mapToItem(page, 0, 0).y;
            if (y < view.contentY)
                view.contentY = Math.max(0, y - unit * 2);
            else if (y + item.height > view.contentY + view.height)
                view.contentY = Math.min(view.contentHeight - view.height, y + item.height - view.height + unit * 2);
            return;
        }
    }

    component Heading: Text {
        color: window.settings.colours.text
        font { pixelSize: window.unit; weight: Font.DemiBold }
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Row2: Column {
        required property string title
        spacing: window.unit * 0.7
        width: parent.width
        Heading { text: parent.title }
    }
    component Pick: Choice {
        settings: window.settings
        unit: window.unit
        width: parent.width
    }
    component Press: PushButton {
        settings: window.settings
        unit: window.unit
    }
    // Opens a list to choose from.
    component Opener: Press {
        required property string choice
        Accessible.name: parent.title + ", " + text
        onClicked: { picker.opener = this; picker.search(choice, []); }
    }
    component Entry: Field {
        settings: window.settings
        unit: window.unit
    }
    component Label: Text {
        height: window.unit * 2
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        color: window.settings.colours.text
        font.pixelSize: window.unit
    }

    Rectangle {
        id: side
        width: Math.min(window.unit * 12, window.width * 0.35)
        height: parent.height
        color: window.settings.colours.panel
        ListView {
            id: list
            anchors { fill: parent; topMargin: window.unit * 0.8 }
            model: window.sections
            currentIndex: window.section
            interactive: contentHeight > height
            activeFocusOnTab: true
            keyNavigationEnabled: false
            Accessible.role: Accessible.List
            Accessible.name: window.title
            Keys.onDownPressed: window.section = Math.min(window.sections.length - 1, window.section + 1)
            Keys.onUpPressed: window.section = Math.max(0, window.section - 1)
            delegate: Rectangle {
                id: entry
                required property string modelData
                required property int index
                readonly property bool current: index === window.section
                width: ListView.view.width
                height: window.unit * 2.2
                color: current ? window.settings.colours.text : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData
                Accessible.selected: current
                Rectangle {
                    visible: entry.current && list.activeFocus
                    anchors { fill: parent; margins: 3 }
                    color: "transparent"
                    border { width: Math.max(2, window.unit * 0.12); color: window.settings.colours.ground }
                }
                Text {
                    x: window.unit
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData
                    color: entry.current ? window.settings.colours.ground : window.settings.colours.text
                    font { pixelSize: window.unit; weight: entry.current ? Font.DemiBold : Font.Normal }
                }
                TapHandler { onTapped: { window.section = entry.index; list.forceActiveFocus(); } }
            }
        }
    }
    Flickable {
        id: view
        anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom; margins: window.unit * 1.4 }
        contentHeight: page.height
        // Leaves room for the outline around whatever has the focus.
        leftMargin: window.unit * 0.4
        topMargin: window.unit * 0.4
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Loader {
            id: page
            width: view.width - window.unit * 0.8
            height: window.section === 2 ? view.height - window.unit * 0.8 : implicitHeight + window.unit
            sourceComponent: window.pages[window.section]
            onLoaded: view.contentY = -view.topMargin
        }
    }
    Shortcut { sequences: [StandardKey.Cancel]; enabled: !picker.visible; onActivated: window.close() }

    Component {
        id: appearance
        Column {
            spacing: window.unit * 1.6
            Row2 {
                title: qsTr("Text size")
                Row {
                    spacing: window.unit * 0.6
                    Press { text: "−"; Accessible.name: qsTr("Smaller"); onClicked: window.settings.fontSize -= 2 }
                    Label { text: window.settings.fontSize; width: window.unit * 3; horizontalAlignment: Text.AlignHCenter }
                    Press { text: "+"; Accessible.name: qsTr("Bigger"); onClicked: window.settings.fontSize += 2 }
                }
            }
            Row2 {
                title: qsTr("Font")
                Opener { choice: "font"; text: window.settings.font }
            }
            Row2 {
                title: qsTr("Theme")
                Pick {
                    title: qsTr("Theme")
                    value: window.settings.theme
                    options: [["system", qsTr("Follow the system")], ["dark", qsTr("Dark")], ["light", qsTr("Light")]]
                    onPicked: value => window.settings.theme = value
                }
            }
            Row2 {
                title: qsTr("Dark theme")
                Opener { choice: "dark-theme"; text: window.settings.darkTheme }
            }
            Row2 {
                title: qsTr("Light theme")
                Opener { choice: "light-theme"; text: window.settings.lightTheme }
            }
            Row2 {
                title: qsTr("Project list")
                Pick {
                    title: qsTr("Project list")
                    value: !window.settings.showProjects ? "hidden" : window.settings.compactProjects ? "compact" : "full"
                    options: [["full", qsTr("Full")], ["compact", qsTr("Compact")], ["hidden", qsTr("Hidden")]]
                    onPicked: value => {
                        window.settings.showProjects = value !== "hidden";
                        if (value !== "hidden")
                            window.settings.compactProjects = value === "compact";
                    }
                }
            }
        }
    }
    Component {
        id: keyboard
        Column {
            spacing: window.unit * 1.6
            Row2 {
                title: qsTr("Shortcut set")
                Pick {
                    title: qsTr("Shortcut set")
                    value: window.settings.keymap
                    options: [["standard", qsTr("Standard")], ["vim", "Vim"], ["emacs", "Emacs"], ["tmux", "tmux"]]
                    onPicked: value => window.settings.keymap = value
                }
            }
            Row2 {
                title: qsTr("Option key as Alt")
                visible: Qt.platform.os === "osx"
                Pick {
                    title: qsTr("Option key as Alt")
                    value: window.settings.optionAsAlt
                    options: [["none", qsTr("Neither")], ["left", qsTr("Left")], ["right", qsTr("Right")], ["both", qsTr("Both")]]
                    onPicked: value => window.settings.optionAsAlt = value
                }
            }
        }
    }
    Component {
        id: shortcuts
        ShortcutList {
            settings: window.settings
            unit: window.unit
        }
    }
    Component {
        id: terminals
        Column {
            spacing: window.unit * 1.6
            Row2 {
                title: qsTr("When Hord closes")
                Pick {
                    title: qsTr("When Hord closes")
                    value: window.settings.keepRunning ? "keep" : "end"
                    options: [["end", qsTr("End terminals")], ["keep", qsTr("Keep terminals running")]]
                    onPicked: value => window.settings.keepRunning = value === "keep"
                }
            }
            Row2 {
                title: qsTr("Settings file")
                Press { text: qsTr("Open settings file"); onClicked: window.fileWanted() }
            }
        }
    }
    component Removable: Item {
        id: entry
        required property string name
        property string detail
        signal removed()
        width: parent.width
        height: window.unit * 2.4
        Label { width: Math.min(implicitWidth, status.x - window.unit); text: entry.name }
        Label { id: status; anchors { right: remove.left; rightMargin: window.unit } text: entry.detail; color: window.settings.colours.soft }
        Press {
            id: remove
            anchors.right: parent.right
            text: qsTr("Remove")
            Accessible.name: qsTr("Remove %1").arg(entry.name)
            onClicked: entry.removed()
        }
    }
    component Problem: Label {
        visible: text
        font.weight: Font.DemiBold
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    Component {
        id: hosts
        Column {
            spacing: window.unit * 1.6
            Row2 {
                title: qsTr("Ansible inventories")
                Repeater {
                    model: window.settings.inventories
                    Removable {
                        required property string modelData
                        required property int index
                        name: modelData
                        detail: window.workspace.inventoryStatus[index] ?? ""
                        onRemoved: window.settings.removeInventory(index)
                    }
                }
                Entry {
                    id: path
                    width: parent.width
                    placeholderText: qsTr("Folder or inventory file")
                    function add() {
                        problem.text = window.settings.addInventory(text);
                        if (!problem.text)
                            clear();
                    }
                    onAccepted: add()
                }
                Row {
                    spacing: window.unit * 0.6
                    Press { text: qsTr("Add"); onClicked: path.add() }
                    Press { text: qsTr("Refresh hosts"); onClicked: window.workspace.refreshHosts() }
                }
                Problem { id: problem; width: parent.width }
            }
        }
    }
    Component {
        id: tools
        Column {
            spacing: window.unit * 1.6
            Row2 {
                title: qsTr("Found on this computer")
                Label { width: parent.width; height: implicitHeight; wrapMode: Text.Wrap; elide: Text.ElideNone; text: window.workspace.foundTools.join(", ") || qsTr("None") }
            }
            Row2 {
                title: qsTr("Your own")
                Repeater {
                    model: window.settings.ownTools
                    Removable {
                        required property var modelData
                        required property int index
                        name: modelData.name || modelData.command
                        detail: modelData.command
                        onRemoved: window.settings.removeTool(index)
                    }
                }
                Entry { id: name; width: parent.width; placeholderText: qsTr("Name") }
                Entry { id: command; width: parent.width; placeholderText: qsTr("Command"); onAccepted: add.click() }
                Press {
                    id: add
                    text: qsTr("Add")
                    onClicked: {
                        wrong.text = window.settings.addTool(name.text, command.text);
                        if (wrong.text)
                            return;
                        name.clear();
                        command.clear();
                    }
                }
                Problem { id: wrong; width: parent.width }
            }
        }
    }
    SearchBox {
        id: picker
        property Item opener
        anchors.fill: parent
        settings: window.settings
        switcher: window.switcher
        unit: window.unit
        onClosed: opener?.forceActiveFocus()
    }
}
