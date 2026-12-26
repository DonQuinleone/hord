.pragma library

// The same menus on both systems. "…" marks an action that asks for something
// more, "-" is a separator, and "tools" becomes a submenu of the AI tools.
const menus = [
    [QT_TR_NOOP("File"), ["new-shell", "tools", "hosts…", "new-project…", "-", "rename…", "close-terminal"]],
    [QT_TR_NOOP("Edit"), ["copy", "copy-with-command", "paste"]],
    [QT_TR_NOOP("Commands"), ["previous-command", "next-command", "extend-previous", "extend-next", "first-command", "last-command", "-", "commands…", "command-mode"]],
    [QT_TR_NOOP("View"), ["search…", "toggle-projects", "-", "bigger", "smaller", "normal-size", "theme…", "full-screen", "-", "top", "bottom", "page-up", "page-down"]],
    [QT_TR_NOOP("Projects"), ["next-project", "previous-project", "-", "rename-project…", "project-colour…", "project-folder…", "close-project"]],
    [QT_TR_NOOP("Window"), ["next-terminal", "previous-terminal", "-", "minimise"]],
    [QT_TR_NOOP("Help"), ["guide", "shortcuts"]]
];

// Fills a menu bar from either Qt.labs.platform or Qt Quick Controls, whose
// menus are built in the same way.
function build(bar, make, extra) {
    for (const [title, items] of menus) {
        const menu = make.menu.createObject(bar, { title: qsTranslate("menus", title) });
        // Only a menu drawn in the window has a place to put its items.
        const place = menu.contentItem ?? menu;
        for (const item of items.concat(extra[title] ?? [])) {
            if (item === "-")
                menu.addItem(make.separator.createObject(place));
            else if (item === "tools")
                menu.addMenu(make.tools.createObject(menu));
            else
                menu.addItem(make.item.createObject(place, { does: item.replace("…", ""), more: item.endsWith("…") }));
        }
        bar.addMenu(menu);
    }
}
