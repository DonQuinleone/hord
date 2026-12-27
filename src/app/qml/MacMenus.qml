import QtQuick
import Qt.labs.platform
import Hord
import "menus.js" as Menus

MenuBar {
    id: bar
    required property Settings settings
    required property Workspace workspace
    signal chosen(string id, int row)

    property Menu context
    function popup(kind, row) {
        context?.destroy();
        context = Menus.context(bar, bar, kind, row);
        context.open();
    }

    function chooseFolder(row) {
        folders.row = row;
        const chosen = workspace.projectFolder(row);
        folders.folder = chosen ? "file://" + chosen.split("/").map(encodeURIComponent).join("/") : StandardPaths.writableLocation(StandardPaths.HomeLocation);
        folders.open();
    }
    readonly property FolderDialog folders: FolderDialog {
        property int row
        acceptLabel: qsTr("Choose")
        onAccepted: bar.workspace.setProjectFolder(decodeURIComponent(folder.toString().replace("file://", "")), row)
    }

    readonly property Component menu: Component { Menu {} }
    readonly property Component separator: Component { MenuSeparator {} }
    readonly property Component item: Component {
        MenuItem {
            property string does
            property bool more
            property int row
            text: bar.settings.label(does) + (more ? "…" : "")
            shortcut: row < 0 ? (bar.settings.shortcuts, bar.settings.menuShortcut(does)) : ""
            enabled: does !== "close-project" || bar.workspace.projectCount > 1
            // macOS moves these into the menu named after the app.
            role: ({ "about": MenuItem.AboutRole, "settings": MenuItem.PreferencesRole, "quit": MenuItem.QuitRole })[does] ?? MenuItem.NoRole
            onTriggered: bar.chosen(does, row)
        }
    }
    readonly property Component tools: Component {
        Menu {
            id: list
            property int row
            title: qsTr("AI tools")
            enabled: bar.workspace.toolNames.length > 0
            readonly property Component tool: Component {
                MenuItem {
                    property int index
                    role: MenuItem.NoRole
                    onTriggered: bar.workspace.openToolAt(index, list.row)
                }
            }
            function fill() {
                clear();
                bar.workspace.toolNames.forEach((name, index) => addItem(tool.createObject(list, { text: name, index: index })));
            }
            Component.onCompleted: fill()
            readonly property Connections watch: Connections {
                target: bar.workspace
                function onToolsChanged() { list.fill(); }
            }
        }
    }

    readonly property Component macros: Component {
        Menu {
            id: list
            property int row
            title: qsTr("Macros")
            function fill() {
                clear();
                for (const name of bar.settings.macroNames)
                    addItem(bar.item.createObject(list, { does: "macro:" + name, text: name, row: -1 }));
                if (bar.settings.macroNames.length)
                    addItem(bar.separator.createObject(list));
                addItem(bar.item.createObject(list, { does: "edit-macros", more: true, row: -1 }));
            }
            Component.onCompleted: fill()
            readonly property Connections watch: Connections {
                target: bar.settings
                function onKeysChanged() { list.fill(); }
            }
        }
    }

    readonly property Component colours: Component {
        Menu {
            id: choice
            property int row
            title: qsTr("Project colour")
            readonly property Component colour: Component {
                MenuItem {
                    property int index
                    role: MenuItem.NoRole
                    checkable: true
                    onTriggered: bar.workspace.setProjectColour(index, choice.row)
                }
            }
            Component.onCompleted: bar.workspace.colourNames().forEach((name, index) =>
                addItem(colour.createObject(choice, { text: name, index: index, checked: index === bar.workspace.colourOfProject(row) })))
        }
    }

    Component.onCompleted: Menus.build(bar, bar, { "File": ["about", "settings…", "quit"] })
}
