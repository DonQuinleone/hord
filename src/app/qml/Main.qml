import QtQuick
import Hord

Window {
    id: window
    required property Settings settings
    required property Workspace workspace
    required property Switcher switcher
    required property Preferences preferences
    required property string guide
    // Labels follow the terminal's text size, a little smaller.
    readonly property real unit: Math.max(13, settings.fontSize * 0.8)

    width: 1200
    height: 800
    // Shown by window.cpp, in the place it was left.
    visible: false
    // Every part paints its own background. Two clear ones on top of each other
    // would not be as clear.
    color: "transparent"
    title: workspace.current?.title || workspace.current?.name || "Hord"

    onClosing: Qt.quit()

    // A menu can be used while another window or a text field has the focus.
    function choose(id, row) {
        const other = others.find(w => w.item?.active)?.item;
        if (other && id === "close-terminal")
            return other.close();
        const field = (other ?? window).activeFocusItem;
        if (field && field !== terminal && typeof field[id] === "function")
            return field[id]();
        if (searchBox.visible)
            searchBox.close();
        run(id, row);
    }
    // Acts on a row of the project list, or on what is open when there is none.
    function run(id, row = -1) {
        if (["quit", "close-terminal", "close-project"].includes(id) && hold.takes(id))
            return;
        act(id, row);
    }
    function act(id, row) {
        if (terminal?.run(id))
            return;
        if (id.startsWith("macro:"))
            return macros.run(id.slice(6));
        workspace.aim(row);
        const number = id.match(/^(terminal|project)-(\d)$/);
        if (number)
            return number[1] === "terminal" ? workspace.selectTerminal(Number(number[2])) : workspace.selectProject(Number(number[2]));
        switch (id) {
        case "search": return searchBox.search("", []);
        case "confirm-paste": return searchBox.search("paste", [terminal.unsafePaste()]);
        case "commands": return searchBox.search("commands", terminal.commands());
        case "links": return searchBox.search("links", terminal.links());
        case "find": return terminal?.openFind();
        case "theme":
        case "keymap":
        case "font":
        case "hosts":
        case "keep-running":
        case "project-colour": return searchBox.search(id, []);
        case "new-shell": return workspace.newShell();
        case "new-tool": return workspace.openPreferredTool();
        case "close-terminal": return workspace.closeTerminal(row);
        case "split-right":
        case "split-down":
            if (row >= 0)
                workspace.selectRow(row);
            return workspace.split(id === "split-down");
        case "go-left": return workspace.stepPane("left");
        case "go-right": return workspace.stepPane("right");
        case "go-up": return workspace.stepPane("up");
        case "go-down": return workspace.stepPane("down");
        case "bigger-split": return workspace.growPane(0.05);
        case "smaller-split": return workspace.growPane(-0.05);
        case "zoom-split": return workspace.zoomPane();
        case "next-terminal": return workspace.step(1);
        case "previous-terminal": return workspace.step(-1);
        case "next-project": return workspace.stepProject(1);
        case "previous-project": return workspace.stepProject(-1);
        case "close-project": return workspace.closeProject(row);
        case "collapse-project": return workspace.toggleProject(row);
        case "move-up": return workspace.moveTerminalBy(-1, row);
        case "move-down": return workspace.moveTerminalBy(1, row);
        case "move-project-up": return workspace.moveProjectBy(-1, row);
        case "move-project-down": return workspace.moveProjectBy(1, row);
        case "move-terminal":
            switcher.row = row;
            return searchBox.search(id, []);
        case "new-project": return ask(id, qsTr("Project name"), "", row);
        case "rename": return (row >= 0 || workspace.current) && ask(id, qsTr("Terminal name"), workspace.terminalName(row), row);
        case "rename-project": return ask(id, qsTr("Project name"), workspace.nameOfProject(row), row);
        case "project-folder": return menus.bar?.chooseFolder ? menus.bar.chooseFolder(row) : ask(id, settings.label(id), workspace.projectFolder(row), row);
        case "toggle-projects": settings.showProjects = !settings.showProjects; return;
        case "compact-projects":
            settings.compactProjects = !settings.compactProjects || !settings.showProjects;
            settings.showProjects = true;
            return;
        case "wider-projects": return settings.stepProjectWidth(1);
        case "narrower-projects": return settings.stepProjectWidth(-1);
        case "bigger": settings.fontSize += 2; return;
        case "smaller": settings.fontSize -= 2; return;
        case "normal-size": return settings.resetFontSize();
        case "refresh-hosts": return workspace.refreshHosts();
        case "settings": return openSettings("");
        case "shortcuts": return openSettings("keyboard");
        case "edit-macros": return openSettings("macros");
        case "toggle-status-bar": settings.showStatusBar = !settings.showStatusBar; return;
        case "edit-status-bar": return openSettings("status-bar");
        case "settings-file": Qt.openUrlExternally("file://" + settings.path()); return;
        case "guide": return guideWindow.open();
        case "about": return aboutWindow.open();
        case "full-screen": return visibility === Window.FullScreen ? showNormal() : showFullScreen();
        case "minimise": return (others.find(w => w.item?.active)?.item ?? window).showMinimized();
        case "quit": return Qt.quit();
        }
    }
    function popup(kind, row, at) { menus.bar?.popup(kind, row, at); }
    property string asked
    property int askedRow
    function ask(id, label, value, row) {
        asked = id;
        askedRow = row;
        searchBox.ask(label, value);
    }

    Surround {
        id: surround
        window: window
        settings: window.settings
        glass: true
    }
    Rectangle {
        width: parent.width
        height: surround.titleBar
        color: window.settings.glass.panel
    }
    Rectangle {
        anchors.fill: area
        color: window.settings.glass.ground
    }
    Macros {
        id: macros
        settings: window.settings
        workspace: window.workspace
        onMessage: text => status.message = text
    }
    Hold {
        id: hold
        settings: window.settings
        onHeld: id => window.act(id, -1)
    }

    Loader {
        id: menus
        // Loaded without blocking, for the reason given in window.cpp.
        asynchronous: true
        y: surround.titleBar
        z: 1
        width: parent.width
        // What the menu bar takes from the window. Shown by Alt while hidden, it goes over the terminal.
        readonly property real room: item && window.settings.showMenuBar ? height : 0
        Component.onCompleted: {
            if (Qt.platform.os !== "osx")
                return setSource("WindowMenus.qml", { settings: window.settings, workspace: window.workspace, unit: Qt.binding(() => window.unit) });
            // The menu bar at the top of the screen.
            if (Qt.platform.pluginName === "cocoa")
                menus.macMenus = Qt.createComponent("MacMenus.qml", Component.Asynchronous);
        }
        property Component macMenus
        readonly property bool ready: macMenus?.status === Component.Ready
        // The menu bar, wherever it is drawn.
        property var bar: item
        onReadyChanged: bar = macMenus.createObject(window, { settings: window.settings, workspace: window.workspace })
        onBarChanged: bar?.chosen.connect(window.choose)
    }
    AltTap {
        onTapped: {
            if (!window.settings.showMenuBar)
                menus.item?.reveal();
        }
    }
    // The other windows exist only while they are open, so that a change of
    // text size does not lay out windows nobody can see.
    component Other: Loader {
        id: other
        active: false
        function open(at) {
            active = true;
            item.open(at);
        }
        readonly property Connections closing: Connections {
            target: other.item
            function onClosing() { Qt.callLater(() => other.active = false); }
        }
    }
    readonly property list<Other> others: [settingsWindow, guideWindow, aboutWindow]
    // The page to come back to.
    property string page
    function openSettings(at) { settingsWindow.open(at || page); }
    Other {
        id: settingsWindow
        sourceComponent: SettingsWindow {
            objectName: "settings"
            settings: window.settings
            workspace: window.workspace
            preferences: window.preferences
            switcher: window.switcher
            unit: window.unit
            onPageChanged: window.page = page
        }
    }
    Other {
        id: guideWindow
        sourceComponent: GuideWindow {
            objectName: "guide"
            settings: window.settings
            unit: window.unit
            text: window.guide
        }
    }
    Other {
        id: aboutWindow
        sourceComponent: AboutWindow {
            objectName: "about"
            settings: window.settings
            unit: window.unit
        }
    }

    // The terminal that the keyboard goes to.
    property TerminalView terminal: null
    // Terminals keep their views while others come and go.
    ListModel { id: panes }
    function showPanes() {
        const wanted = workspace.panes.length;
        while (panes.count < wanted)
            panes.append({});
        if (panes.count > wanted)
            panes.remove(wanted, panes.count - wanted);
        if (terminal === views.itemAt(workspace.pane))
            return;
        terminal = views.itemAt(workspace.pane);
        status.message = "";
        if (!searchBox.visible)
            terminal.forceActiveFocus();
    }
    Component.onCompleted: showPanes()
    Item {
        id: area
        anchors { left: projects.right; right: parent.right; top: menus.top; topMargin: menus.room; bottom: parent.bottom; bottomMargin: status.room }
        opacity: searchBox.visible && !window.switcher.choice.endsWith("theme") ? 0.35 : 1
        Behavior on opacity { NumberAnimation { duration: window.settings.motion } }
        Repeater {
            id: views
            model: panes
            TerminalPane {
                objectName: "terminal"
                settings: window.settings
                workspace: window.workspace
                unit: window.unit
                onAction: id => window.run(id)
                onMessage: text => status.message = text
                onSessionChanged: status.message = ""
            }
        }
        Repeater {
            model: Math.max(0, panes.count - 1)
            Divider {
                settings: window.settings
                workspace: window.workspace
            }
        }
    }
    EmptyProject {
        visible: !window.workspace.current && !searchBox.visible
        anchors.centerIn: area
        width: Math.min(window.unit * 22, area.width - window.unit)
        settings: window.settings
        unit: window.unit
        onChosen: id => window.run(id)
    }
    ProjectList {
        id: projects
        objectName: "projects"
        visible: window.settings.showProjects
        width: visible ? implicitWidth : 0
        anchors { left: parent.left; top: menus.top; topMargin: menus.room; bottom: parent.bottom; bottomMargin: status.room }
        settings: window.settings
        workspace: window.workspace
        unit: window.unit
        onChosen: window.terminal.forceActiveFocus()
        // macOS runs the menu before this returns, and a choice can remove the
        // row that was clicked, so let the click finish first.
        onMenuWanted: (kind, row, at) => Qt.callLater(window.popup, kind, row, at)
    }
    StatusBar {
        id: status
        objectName: "status"
        anchors { right: parent.right; bottom: parent.bottom }
        settings: window.settings
        workspace: window.workspace
        terminal: window.terminal
        unit: window.unit
        onChosen: id => window.run(id)
        onMenuWanted: at => Qt.callLater(window.popup, "status", -1, at)
    }
    SearchBox {
        id: searchBox
        objectName: "search"
        anchors { left: projects.right; right: parent.right; top: menus.top; topMargin: menus.room; bottom: parent.bottom; bottomMargin: status.room }
        settings: window.settings
        switcher: window.switcher
        unit: window.unit
        onClosed: window.terminal.forceActiveFocus()
        onAnswered: text => {
            switch (window.asked) {
            case "new-project": return window.workspace.newProject(text);
            case "rename": return window.workspace.rename(text, window.askedRow);
            case "rename-project": return window.workspace.renameProject(text, window.askedRow);
            case "project-folder": return window.workspace.setProjectFolder(text, window.askedRow);
            }
        }
    }
    HoldMessage {
        objectName: "hold"
        anchors.centerIn: parent
        width: Math.min(implicitWidth, window.width - window.unit * 2)
        hold: hold
        settings: window.settings
        workspace: window.workspace
        unit: window.unit
    }
    Connections {
        target: window.switcher
        function onAction(id) { window.run(id); }
        function onCommand(index) { terminal.showCommand(index); }
    }
    Connections {
        target: window.workspace
        function onCurrentChanged() { window.showPanes(); }
        function onOpened() { views.itemAt(window.workspace.pane).appear(); }
        function onMessage(text) { status.message = text; }
    }
    Connections {
        target: window.settings
        function onProblem(text) { status.message = text; }
    }
}
