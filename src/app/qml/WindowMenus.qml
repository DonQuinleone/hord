import QtQuick
import QtQuick.Controls.Basic
import Hord
import "menus.js" as Menus

// The menu bar inside the window, for systems without one of their own.
MenuBar {
    id: bar
    objectName: "menuBar"
    required property Settings settings
    required property Workspace workspace
    required property real unit
    signal chosen(string id, int row)
    visible: settings.showMenuBar || revealed

    // Shown for a moment while it is hidden, until its menus close.
    property bool revealed
    readonly property bool opened: menus.some(menu => menu.visible)
    function reveal() {
        revealed = true;
        itemAt(0)?.triggered();
    }
    onOpenedChanged: {
        if (!opened)
            Qt.callLater(() => revealed = revealed && opened);
    }
    readonly property AltTap altTap: AltTap {
        onTapped: {
            if (!bar.settings.showMenuBar && bar.Window.active)
                bar.reveal();
        }
    }

    property Menu context
    function popup(kind, row, at) {
        context?.destroy();
        context = Menus.context(bar, bar, kind, row);
        context.popup(bar, bar.mapFromItem(null, at));
    }

    background: Rectangle {
        color: bar.settings.glass.panel
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: bar.settings.colours.line
        }
    }
    delegate: MenuBarItem {
        id: heading
        padding: bar.unit * 0.45
        leftPadding: bar.unit * 0.7
        rightPadding: leftPadding
        contentItem: Text {
            text: heading.text
            color: heading.highlighted ? bar.settings.colours.ground : bar.settings.colours.text
            font.pixelSize: bar.unit
        }
        background: Rectangle { color: heading.highlighted ? bar.settings.colours.text : "transparent" }
    }

    component Entry: MenuItem {
        id: entry
        property string keys
        property color swatch: "transparent"
        width: parent?.width ?? implicitWidth
        implicitWidth: name.implicitWidth + hint.implicitWidth + bar.unit * 4.4
        implicitHeight: bar.unit * 2
        arrow: null
        indicator: null
        contentItem: Item {
            Text {
                id: name
                x: bar.unit * 0.4
                anchors.verticalCenter: parent.verticalCenter
                text: entry.text
                color: !entry.enabled ? bar.settings.colours.soft : entry.highlighted ? bar.settings.colours.ground : bar.settings.colours.text
                font.pixelSize: bar.unit
            }
            Rectangle {
                visible: entry.swatch.a > 0
                x: name.x + name.implicitWidth + bar.unit * 0.8
                anchors.verticalCenter: parent.verticalCenter
                width: bar.unit * 0.55
                height: bar.unit * 1.25
                radius: bar.unit * 0.12
                color: entry.swatch
            }
            Text {
                id: hint
                anchors { right: parent.right; rightMargin: bar.unit * 0.4; verticalCenter: parent.verticalCenter }
                text: entry.subMenu ? "›" : entry.keys
                color: entry.highlighted ? name.color : bar.settings.colours.soft
                font.pixelSize: bar.unit
            }
        }
        background: Rectangle { color: entry.highlighted ? bar.settings.colours.text : "transparent" }
    }
    component Sheet: Menu {
        id: sheet
        delegate: Entry {}
        background: Rectangle {
            color: bar.settings.colours.raised
            border { width: 2; color: bar.settings.colours.line }
        }
        padding: 2
        function widen() {
            let widest = 0;
            for (let i = 0; i < count; ++i)
                widest = Math.max(widest, itemAt(i).implicitWidth);
            width = widest + 2 * padding;
        }
        onAboutToShow: widen()
    }
    readonly property Component menu: Component { Sheet {} }
    readonly property Component separator: Component {
        MenuSeparator {
            padding: bar.unit * 0.3
            contentItem: Rectangle { implicitHeight: 2; color: bar.settings.colours.line }
        }
    }
    readonly property Component item: Component {
        Entry {
            property string does
            property bool more
            property int row
            enabled: does !== "close-project" || bar.workspace.projectCount > 1
            text: bar.settings.label(does) + (more ? "…" : "")
            keys: row >= 0 ? "" : (bar.settings.shortcuts.find(row => row.id === does) ?? {}).keys ?? ""
            // The menu gives the focus back as it closes, so act after that.
            onTriggered: Qt.callLater(bar.chosen, does, row)
        }
    }
    readonly property Component tools: Component {
        Sheet {
            id: list
            property int row
            title: qsTr("AI tools")
            enabled: bar.workspace.toolNames.length > 0
            readonly property Component tool: Component {
                Entry {
                    property int index
                    onTriggered: bar.workspace.openToolAt(index, list.row)
                }
            }
            function fill() {
                while (count)
                    removeItem(itemAt(0));
                bar.workspace.toolNames.forEach((name, index) => addItem(tool.createObject(list.contentItem, { text: name, index: index })));
            }
            Component.onCompleted: fill()
            Connections {
                target: bar.workspace
                function onToolsChanged() { list.fill(); }
            }
        }
    }

    readonly property Component macros: Component {
        Sheet {
            id: list
            property int row
            title: qsTr("Macros")
            function fill() {
                while (count)
                    removeItem(itemAt(0));
                for (const name of bar.settings.macroNames)
                    addItem(bar.item.createObject(list.contentItem, { does: "macro:" + name, text: name, row: -1 }));
                if (count)
                    addItem(bar.separator.createObject(list.contentItem));
                addItem(bar.item.createObject(list.contentItem, { does: "edit-macros", more: true, row: -1 }));
            }
            Component.onCompleted: fill()
            Connections {
                target: bar.settings
                function onKeysChanged() { list.fill(); }
            }
        }
    }

    readonly property Component colours: Component {
        Sheet {
            id: choice
            property int row
            title: qsTr("Project colour")
            readonly property Component colour: Component {
                Entry {
                    property int index
                    swatch: bar.settings.projectColours[index]
                    keys: index === bar.workspace.colourOfProject(choice.row) ? "✓" : ""
                    onTriggered: bar.workspace.setProjectColour(index, choice.row)
                }
            }
            Component.onCompleted: bar.workspace.colourNames().forEach((name, index) => addItem(colour.createObject(choice.contentItem, { text: name, index: index })))
        }
    }

    Component.onCompleted: Menus.build(bar, bar, { "File": ["-", "quit"], "Edit": ["-", "settings…"], "Help": ["about"] })
}
