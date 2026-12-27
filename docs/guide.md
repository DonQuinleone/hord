# Hord guide

Hord groups terminals into projects and remembers where you typed each command. Everything works from the keyboard, and everything is in the menus too. Shortcuts below are written for macOS. On Linux, use Ctrl+Shift instead of Cmd, and Ctrl+Alt+Shift instead of Cmd+Shift.

![A project list on the left, and a command with its output highlighted](images/command-dark.png)

## Start here

| To | Press |
| --- | --- |
| Open a terminal | Cmd+T |
| Connect to a server | Cmd+O, then type part of its name |
| Go back to a command you ran | Cmd+Up |
| Copy its output | Cmd+C |
| Find anything | Cmd+K |
| See every shortcut | Cmd+? |
| Change settings | Cmd+, |

## Copy a command's output

1. Press Cmd+Up. The last command and its output are highlighted, and the bar at the bottom says which command it is.
2. Press Cmd+Up or Cmd+Down to reach the one you want. Add Shift to include several.
3. Press Cmd+C to copy the output, or Cmd+Shift+C to include the command line.

Cmd+C without a highlight copies the output of the last command. When several commands are highlighted, their command lines are always copied too, so you can tell the outputs apart.

This works the same over SSH, in nested sessions and in any shell, because Hord notes where you were when you started typing. Nothing is installed on the server. Lines typed without being shown, such as passwords, are not remembered.

Pasting text that would run at once asks first, unless the shell can tell a paste from typing, as most modern shells can.

Cmd+J lists every command with the length of its output. Type to filter, and press Return to go to one.

### How Hord knows where output ends

bash, zsh and fish tell Hord where each prompt, command and output begins, so a copy is exact whatever the prompt looks like. Hord starts them with a short script of its own and changes none of your files. bash needs version 4.4 or later, and the bash that comes with macOS is older. ble.sh works too. "Mark commands" under Terminal in the settings turns this off.

For other shells, and for hosts you reach over SSH, Hord remembers where you typed and compares prompts. That works for prompts of several lines, but it can go wrong when the output looks like a prompt. To make a host exact as well, add what you type after `ssh` to `"markedHosts"`. Hord then sends the script along with each connection. It leaves nothing on the host, and any shell other than bash, zsh and fish starts as usual.

## Command mode

Ctrl+Shift+Space enters command mode, where single keys move and copy. What the keys are depends on the shortcut set.

| Action | Standard | Vim | Emacs | tmux |
| --- | --- | --- | --- | --- |
| Previous or next command | Up, Down | k, j | p, n | k, j |
| Extend to previous or next | Shift+Up, Shift+Down | K, J | P, N | K, J |
| Start or stop extending | | v | Ctrl+Space | Space |
| First or last command | Home, End | g g, G | Alt+<, Alt+> | g, G |
| Copy output | Return | y | w or Alt+W | Return |
| Copy with the command | Shift+Return | Y | W | Shift+Return |
| Find a command | | / | Ctrl+S | / |
| Leave | Escape | i, a, q or Escape | q, Ctrl+G or Escape | q or Escape |

Vim's command mode also has h and l for terminals, H and L for projects, p to paste, : to search, and Ctrl+U, Ctrl+D, Ctrl+B and Ctrl+F to scroll.

The keys in the Standard column work in every set. Choose a set under Keyboard in the settings.

## Find anything

Cmd+K searches open terminals, hosts, new terminals and every action with its shortcut.

![The search box, showing open terminals, hosts from Ansible and SSH config, and new terminals](images/search-dark.png)

## Projects and terminals

| Action | macOS | Linux |
| --- | --- | --- |
| New terminal | Cmd+T | Ctrl+Shift+T |
| New AI terminal | Cmd+Shift+T | Ctrl+Alt+Shift+T |
| Connect to a host | Cmd+O | Ctrl+Shift+O |
| New project | Cmd+N | Ctrl+Shift+N |
| Rename terminal | Cmd+R | Ctrl+Shift+R |
| Close terminal | Cmd+W | Ctrl+Shift+W |
| Next or previous terminal | Cmd+], Cmd+[ | Ctrl+Shift+Right, Ctrl+Shift+Left |
| Next or previous project | Cmd+Shift+], Cmd+Shift+[ | Ctrl+Alt+Shift+Right, Ctrl+Alt+Shift+Left |
| Terminal 1 to 9 in this project | Cmd+1 to Cmd+9 | Alt+1 to Alt+9 |
| Project 1 to 9 | Cmd+Option+1 to Cmd+Option+9 | Ctrl+Alt+1 to Ctrl+Alt+9 |
| Move terminal up or down | Cmd+Option+Up, Cmd+Option+Down | Alt+Shift+Up, Alt+Shift+Down |
| Move project up or down | Cmd+Option+Shift+Up, Cmd+Option+Shift+Down | Alt+Shift+Page Up, Alt+Shift+Page Down |
| Collapse or expand project | Cmd+Option+B | Alt+Shift+B |
| Show or hide the project list | Cmd+B | Ctrl+Shift+B |
| Compact project list | Cmd+Shift+B | Ctrl+Alt+Shift+B |
| Wider or narrower project list | Cmd+Option+Right, Cmd+Option+Left | Alt+Shift+Right, Alt+Shift+Left |
| Paste | Cmd+V | Ctrl+Shift+V |
| Bigger, smaller or normal text | Cmd+=, Cmd+-, Cmd+0 | Ctrl+=, Ctrl+-, Ctrl+0 |
| Scroll a page | Shift+Page Up, Shift+Page Down | Shift+Page Up, Shift+Page Down |

Each project remembers the terminal you had open in it, and goes back to it when you return, even after a restart.

A project has a name, a colour and a folder for new terminals. New terminals in the project start in that folder, and terminals already open stay where they are. Change these from the Projects menu, or right-click a project or terminal in the list. A right click acts on that row and leaves the open terminal where it is.

Drag a project or terminal to move it. A line shows where it will go, and a terminal can go into another project. The Window and Projects menus do the same from the keyboard, and Move terminal to project lists the projects by name.

![Dragging a terminal into the project above, with a line where it will go](images/arrange-dark.png)

Click the arrow beside a project to collapse it. A collapsed project still says when one of its terminals is waiting or done.

Drag the edge of the list to resize it, and double-click the edge to go back to the usual width. Make it narrow enough and it turns compact: a coloured block with the first letter of each project, and an icon and number for each terminal. A dot in place of the number means something happened there.

![The compact project list](images/compact-dark.png)

A word beside a terminal says what happened while you were elsewhere: Done after a command that took more than five seconds, Bell, Waiting when an AI tool wants you, and Ended. Press Return in an ended terminal to start it again.

The tmux set uses Ctrl+B as its prefix: c, n, p, w, s, &, comma and the numbers do what tmux users expect, and Ctrl+B [ enters command mode.

## AI tools

Claude Code, Codex, OpenCode, Gemini, Copilot and Aider appear in the File menu and in Cmd+K when they are installed. Add any other under AI Tools in the settings, and choose there which one New AI terminal opens.

![An AI tool waiting for an answer](images/tool-dark.png)

## Hosts

Hosts come from `~/.ssh/config`, `~/.ssh/known_hosts` and any Ansible inventories you add under Hosts in the settings. Cmd+O lists them. For a server that is not listed, type it there as `user@host` or `user@host:port`. Hord runs your own `ssh`, so keys, agents and jump hosts work as they do in a shell. Hosts whose names could be mistaken for shell syntax are left out.

"Refresh hosts", also under Hosts, reads them all again.

## Open and close Hord

"When Hord opens" under General in the settings decides what you find when you come back:

| Choice | What opens |
| --- | --- |
| Home only | One project with one terminal, every time. Other projects are not kept. |
| Projects from last time | Your projects, with no terminals open in them. This is how Hord starts out. |
| Projects and terminals from last time | Each terminal with what it showed, and a new shell below that in the same folder. SSH hosts connect again and AI tools start again when you open them. |
| Projects I choose | A list you write yourself, or fill from the projects that are open. |

For the third choice, Hord saves what each terminal showed when you quit. That can include anything secret that was on screen. The files are in `~/.local/share/hord/history` on Linux and `~/Library/Application Support/hord/history` on macOS, only your account can read them, and closing a terminal or changing the setting deletes them.

"When Hord closes" can keep terminals running instead of ending them. Those always come back as they were, whichever choice you made above, until you restart the computer.

The window opens where you left it, or always maximised or in full screen.

Quitting and closing a terminal ask you to hold the shortcut for a second, and a quick press only says so. Menus act at once. Both can be turned off under General.

![Hold Cmd+W to close the terminal](images/hold-dark.png)

In a project with no terminals, press Return to open one.

## Themes

Theme in the View menu lists Hord's own two themes and about 70 popular ones, including Catppuccin, Dracula, Gruvbox, Nord, Solarized and Tokyo Night. Type to filter. Hord shows each one as you move through the list, Return keeps it and Escape goes back.

![The list of themes, with one shown in the window behind it](images/themes.png)

Hord remembers one dark and one light theme. "Follow the system" switches between them with the rest of the computer. For the most contrast, try Modus Vivendi or Modus Operandi.

## Settings

Cmd+, opens the settings, and Escape closes them. Changes apply at once.

On macOS this is a standard settings window with standard text. To reach its buttons and menus with Tab, turn on Keyboard navigation under Keyboard in System Settings.

![The Appearance settings on macOS](images/settings-macos.png)

On Linux, Hord draws the same pages at your own text size. The arrow keys choose a page and Tab moves through it.

![The Appearance settings on Linux](images/settings-linux.png)

Keyboard lists every action and its keys. Type to filter, press Return on one, then press its new keys. Remove takes a shortcut away, and Reset brings back the original.

Everything is kept in `~/.config/hord/settings.json`, which you can also edit. Changes apply as soon as you save.

```json
{
  "font": "Hack Nerd Font",
  "fontSize": 14,
  "normalFontSize": 14,
  "theme": "system",
  "darkTheme": "Kanagawa Wave",
  "lightTheme": "Hord Light",
  "keymap": "vim",
  "keepRunning": true,
  "opens": "terminals",
  "window": "maximised",
  "markCommands": true,
  "markedHosts": ["admin@web1.example.com"],
  "showProjects": true,
  "compactProjects": false,
  "projectWidth": 13.5,
  "optionAsAlt": "left",
  "ansible": ["~/ansible"],
  "tools": [{ "name": "My agent", "command": "my-agent --chat", "icon": "tool" }],
  "keys": {
    "terminal": { "Mod+P": "search", "Mod+J": null },
    "command": { "x": "copy" }
  }
}
```

- `fontSize` is any size from 6 to 200. The project list, search box and bottom bar scale with it. `normalFontSize` is the size Cmd+0 goes back to.
- `theme` is `dark`, `light` or `system`. `darkTheme` and `lightTheme` name the theme for each.
- `projectWidth` is the width of the project list, in multiples of its text size.
- `keymap` is `standard`, `vim`, `emacs` or `tmux`.
- `optionAsAlt` is for macOS: `left`, `right`, `both` or `none`. Other Option keys type symbols.
- `ansible` lists project folders, which use their own `ansible.cfg`, or inventory files.
- `keys` changes single shortcuts. `Mod` is Cmd on macOS and Ctrl+Shift on Linux, a space separates keys pressed in turn, and `null` removes a shortcut. The action names are in [standard.json](../src/app/keymaps/standard.json) and [vim.json](../src/app/keymaps/vim.json).

## Limits

- Each terminal keeps up to 128 MB of history. Once a command's first line has gone, its output can no longer be copied as a whole.
- A command typed before the previous one has finished may not be remembered.
