.pragma library

// The same menus on both systems. "…" marks an action that asks for something
// more, "-" is a separator, and "tools", "colours" and "macros" become submenus.
const menus = [
    [QT_TR_NOOP("File"), ["new-shell", "new-tool", "tools", "hosts…", "new-project…", "-", "rename…", "close-terminal"]],
    [QT_TR_NOOP("Edit"), ["copy", "copy-with-command", "paste"]],
    [QT_TR_NOOP("Commands"), ["previous-command", "next-command", "extend-previous", "extend-next", "first-command", "last-command", "-", "commands…", "links…", "command-mode", "-", "macros"]],
    [QT_TR_NOOP("View"), ["search…", "toggle-projects", "compact-projects", "wider-projects", "narrower-projects", "toggle-status-bar", "-", "bigger", "smaller", "normal-size", "theme…", "full-screen", "-", "top", "bottom", "page-up", "page-down"]],
    [QT_TR_NOOP("Projects"), ["next-project", "previous-project", "-", "collapse-project", "move-project-up", "move-project-down", "-", "rename-project…", "project-colour…", "project-folder…", "close-project"]],
    [QT_TR_NOOP("Window"), ["next-terminal", "previous-terminal", "-", "split-right", "split-down", "go-left", "go-right", "go-up", "go-down", "bigger-split", "smaller-split", "zoom-split", "-", "move-up", "move-down", "move-terminal…", "-", "minimise"]],
    [QT_TR_NOOP("Help"), ["guide", "shortcuts"]]
];

// What a right click on the project list or the status bar offers.
const contexts = {
    "project": ["new-shell", "tools", "hosts…", "-", "rename-project…", "colours", "project-folder…", "-", "collapse-project", "move-project-up", "move-project-down", "-", "close-project"],
    "terminal": ["rename…", "close-terminal", "-", "split-right", "split-down", "-", "move-up", "move-down", "move-terminal…", "-", "new-shell", "tools", "hosts…"],
    "list": ["new-project…"],
    "status": ["toggle-status-bar", "edit-status-bar…"]
};

// Qt.labs.platform and Qt Quick Controls build menus in the same way. Items
// act on a row of the project list, or on what is open when the row is -1.
function fill(menu, items, make, row) {
    // Only a menu drawn in the window has a place to put its items.
    const place = menu.contentItem ?? menu;
    for (const item of items) {
        if (item === "-")
            menu.addItem(make.separator.createObject(place));
        else if (["tools", "colours", "macros"].includes(item))
            menu.addMenu(make[item].createObject(menu, { row: row }));
        else
            menu.addItem(make.item.createObject(place, { does: item.replace("…", ""), more: item.endsWith("…"), row: row }));
    }
    return menu;
}

function build(bar, make, extra) {
    for (const [title, items] of menus)
        bar.addMenu(fill(make.menu.createObject(bar, { title: qsTranslate("menus", title) }), items.concat(extra[title] ?? []), make, -1));
}

function context(bar, make, kind, row) {
    return fill(make.menu.createObject(bar), contexts[kind], make, row);
}
