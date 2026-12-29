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

Copied files paste as their paths, quoted for the shell. A copied image, such as a screenshot, is saved as a PNG that only you can read and pastes as its path, which is how Claude Code and Codex take an image. Saved images older than a day are removed when another is pasted. Files and text can also be dragged into a terminal.

Cmd+J lists every command with the length of its output. Type to filter, and press Return to go to one.

### Hide secrets in what you copy

"Hide secrets in what is copied" under Redaction in the settings puts asterisks over secrets in everything you copy, one for each character, so the rest keeps its shape. It is off until you turn it on. The bar at the bottom says how many things were hidden.

Hord finds secrets with rules. Its stock rules look for AWS keys, GitHub, GitLab, Slack, Stripe, OpenAI and Anthropic tokens, Google API keys, npm tokens, JWTs, private keys, passwords in addresses such as `https://user:password@host`, Authorization and Bearer headers, and values after names such as `password=`, `secret:`, `token=` or `api_key:`, though not after `:=` or `==`, which are code. The Rules list on the Redaction page shows them all, and lets you add and remove them. A rule is either a glob, such as `*@example.com` or `sk-*`, where `*` stands for any characters and `?` for one, matched against whole words; or a regular expression, which hides the first of its groups that matched, or the whole match if it has none. "Restore Stock Rules" puts the stock rules back as they were shipped and keeps your own.

The rules live in `redaction.json`, next to the settings file, which "Open Rules File" opens. Hord writes it with the stock rules when you first turn hiding on, and reads it from then on. To change a rule or turn one off, edit the file, and Hord picks up the change:

```json
{
  "rules": [
    { "name": "Mail", "kind": "glob", "pattern": "*@example.com", "enabled": true },
    { "name": "Order numbers", "kind": "regex", "pattern": "\\bORD-(\\d+)", "enabled": false }
  ]
}
```

"Look for secrets with" can also ask a local model to find what the rules missed, and Hord hides only text that is really there. Nothing leaves your computer. Hord offers two models and recommends one for your computer's memory and chip:

| Model | Download | Recommended for |
| --- | --- | --- |
| Llama 3.2 3B Instruct | 2.0 GB | up to 24 GB of memory, or any amount without Apple silicon |
| Qwen2.5 7B Instruct | 4.7 GB | more than 24 GB with Apple silicon |

"Download Model" fetches the model from Hugging Face, and llama.cpp's server from its GitHub releases the first time, checks the size and SHA-256 of each, and keeps them in `~/Library/Application Support/hord` on macOS and `~/.local/share/hord` on Linux. The list shows how far a download has got, and "Cancel Download" stops it. "Remove Model" deletes it again, and the server with the last one. While hiding with a model is on, Hord runs the server on a free port of your computer only, with a key that changes each time, and stops it when you turn that off or quit. Without Apple silicon the server runs on the processor alone.

The model list also offers Ollama, when it is running, whose smallest model Hord then asks. Until you choose, Hord asks the recommended model once it is downloaded, and Ollama before that.

If the model takes longer than 3 seconds, as it can while it loads just after you turn it on, or the copy is longer than 8,000 characters, Hord copies what the rules hid. The clipboard only ever gets the hidden version.

### Newest command at the top

"Show the newest command at the top" under Behaviour in the settings turns the window round. The prompt is on the first line, the last command and its output come next, and older commands follow. Output still reads from top to bottom.

![The prompt on the first line, with the newest command below it](images/newest-dark.png)

The shortcuts go the way they point: Cmd+Down goes to the command below, which is an older one. While a command is running, the window shows the end of its output. Full-screen programs look as usual.

### How Hord knows where output ends

bash, zsh and fish tell Hord where each prompt, command and output begins, so a copy is exact whatever the prompt looks like. Hord starts them with a short script of its own and changes none of your files. bash needs version 4.4 or later, and the bash that comes with macOS is older. ble.sh works too. "Mark commands" under Behaviour in the settings turns this off.

For other shells, and for hosts you reach over SSH, Hord remembers where you typed and compares prompts. That works for prompts of several lines, but it can go wrong when the output looks like a prompt. To make hosts exact as well, add them to "Mark commands on" under Remotes in the settings: a single host, an Ansible group, or everything from one source. Hord then sends the script along with each new connection. It leaves nothing on the host, and any shell other than bash, zsh and fish starts as usual.

## Find anything

Cmd+K searches open terminals, hosts, new terminals and every action with its shortcut.

![The search box, showing open terminals, hosts from Ansible and SSH config, and new terminals](images/search-dark.png)

### Find text in a terminal

Cmd+F, or Ctrl+Shift+F on Linux, opens a find bar over the terminal. Hord highlights every match on the screen and in the history as you type, and the current one more strongly. Enter goes to the next one away from the prompt and Shift+Enter back towards it, scrolling the terminal to each; the arrows go up and down the window. The bar counts the matches, and Aa matches the case of what you typed. Escape closes it and takes you back to the terminal.

![The find bar over a terminal, with every match of nginx highlighted](images/find-dark.png)

## Links

Web and mail addresses are underlined and bold, and so are links that programs mark, whatever their text says. Hold Cmd, or Ctrl+Shift on Linux, and click one to open it.

- An address that goes over several lines is one link, whichever line you click. That includes one that a program broke itself, for example in a tmux pane or with an indent.
- When a link's text isn't its address, holding the keys over it shows where it goes.
- Cmd+L, or Ctrl+Shift+L on Linux, lists the links in the terminal, newest first.

Only web and mail addresses open. Links to files don't, so nothing a program prints can make a click start something on your computer.

![Links in the terminal, one of them over three lines of a tmux pane](images/links-dark.png)

## Projects and terminals

| Action | macOS | Linux |
| --- | --- | --- |
| New terminal | Cmd+T | Ctrl+Shift+T |
| New AI terminal | Cmd+Shift+T | Ctrl+Alt+Shift+T |
| Connect to a remote | Cmd+O | Ctrl+Shift+O |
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
| Show or hide the status bar | Cmd+/ | |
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

## Splits

| Action | macOS | Linux |
| --- | --- | --- |
| Split right | Cmd+D | Ctrl+Shift+D |
| Split down | Cmd+Shift+D | Ctrl+Alt+Shift+D |
| Go to the split on one side | Ctrl+Cmd+arrow | Ctrl+Alt+arrow |
| Bigger or smaller split | Ctrl+Cmd+=, Ctrl+Cmd+- | Ctrl+Alt+=, Ctrl+Alt+- |
| Zoom split | Cmd+Shift+Return | Ctrl+Alt+Shift+Return |

A split opens a new terminal beside the one you are in, or below it, in the same folder. The one that gets your typing has a frame in the project's colour. Click another to go to it, and drag the line between two to resize them.

![Three terminals split in one window](images/splits-dark.png)

Zoom split gives the whole window to one terminal until you press it again or go to another.

Each split is an ordinary terminal in the project list, with its own number. Going to any of them shows them all, and closing one gives its room to the terminal it was split with. A terminal that you move to another project leaves its split. Splits come back when Hord opens if their terminals do.

The vim, emacs and tmux sets have their own keys for splits, under Shortcut sets.

## Shortcut sets

Choose a set under Keyboard in the settings. Every set keeps the shortcuts above, and the vim, emacs and tmux sets add their own keys behind a prefix, in that tool's way: Ctrl+W for vim, Ctrl+X for emacs and Ctrl+B for tmux. Press the prefix, let go, then press the next key. A key after the prefix that is not in the set does nothing.

| Action | Vim | Emacs | tmux |
| --- | --- | --- | --- |
| New terminal | Ctrl+W n | Ctrl+X Ctrl+F | Ctrl+B c |
| Close terminal | Ctrl+W c or q | Ctrl+X k or 0 | Ctrl+B x or & |
| Split right | Ctrl+W v | Ctrl+X 3 | Ctrl+B % |
| Split down | Ctrl+W s | Ctrl+X 2 | Ctrl+B " |
| Go to the split on one side | Ctrl+W h, j, k or l | | Ctrl+B arrow |
| Bigger or smaller split | Ctrl+W +, Ctrl+W - | Ctrl+X ^ or }, Ctrl+X { | |
| Zoom split | Ctrl+W o | Ctrl+X 1 | Ctrl+B z |
| Next or previous terminal | Ctrl+W w, Ctrl+W W | Ctrl+X o or Right, Ctrl+X Left | Ctrl+B n or o, Ctrl+B p |
| Terminal 1 to 9 | | | Ctrl+B 1 to Ctrl+B 9 |
| Next or previous project | | | Ctrl+B ), Ctrl+B ( |
| Previous or next command | | Ctrl+X [, Ctrl+X ] | |
| Find anything | Ctrl+W / | Ctrl+X b | Ctrl+B w |
| Rename terminal or project | | | Ctrl+B comma, Ctrl+B $ |
| Show or hide the project list | | | Ctrl+B s |
| Paste | | | Ctrl+B ] |
| Scroll a page up | | | Ctrl+B Page Up |
| See every shortcut | | | Ctrl+B ? |
| Send the prefix to the program | Ctrl+W Ctrl+W | Ctrl+X Ctrl+X | Ctrl+B Ctrl+B |

Ctrl here is the Control key on macOS too. A prefix belongs to Hord, so a program that uses the same key gets it only when you press it twice. In the vim set that is Ctrl+W, which deletes the word before the cursor in most shells and starts vim's own window commands. In the emacs set it is Ctrl+X, which starts two-key commands in shells and in emacs, and quits nano. Every other key goes to the program as usual.

## AI tools

Hord looks for the AI tools that are installed on your computer, and lists them with their logos in the File menu, in Cmd+K and under AI Tools in the settings. Choose there which one New AI terminal (Cmd+Shift+T) opens.

It knows Claude Code, Codex, OpenCode, Gemini CLI, GitHub Copilot, Cursor, Amp, Grok, Junie, Kiro, Mistral Vibe, Qwen Code, Kimi, Kilo Code, Cline, Goose, OpenHands, Pi, CodeBuddy, Aider, Crush, Droid and Auggie. Add any other with the command that starts it, or add one of these again with your own options, such as `claude --resume`.

![The AI Tools settings](images/settings-tools.png)


![An AI tool waiting for an answer](images/tool-dark.png)

## Remotes

A remote is a host you reach over SSH. Cmd+O connects to one. Type `user@host` or `user@host:port`, or choose one from the list. Hord runs your own `ssh`, so keys, agents and jump hosts work as they do in a shell.

The list starts out empty. Choose where to read them from under Remotes in the settings:

| Source | What Hord reads |
| --- | --- |
| SSH config | `~/.ssh/config` and the files it includes |
| Known hosts | `~/.ssh/known_hosts`, apart from hashed names |
| Ansible inventory | A folder with its own `ansible.cfg`, or any inventory, through `ansible-inventory` |
| Terraform or OpenTofu | The servers in a folder's state, wherever it is kept, or in a state file |
| Tailscale | Every device that is not a phone |
| NetBird | Every peer |
| Coder | Your workspaces, without needing `coder config-ssh` |
| Command | What a command prints: one `user@host:port` on each line, with a name after it if you like, or a dynamic Ansible inventory |

Each source says how many hosts it gave, or what went wrong. When a host is in several, the first one wins. "Refresh Remotes" reads them all again.

Terraform state can hold secrets. Hord reads it from the program's output, and keeps only the names and addresses. It knows the servers of the larger providers, and `ansible_host` resources from the Ansible provider for any other. Hosts whose names could be mistaken for shell syntax are left out.

![Choosing where remotes come from](images/settings-remotes.png)

## Open and close Hord

"When Hord launches" under General in the settings decides what you find when you come back:

| Choice | What opens |
| --- | --- |
| New session | One project with one terminal, every time. Other projects are not kept. |
| Restore projects | Your projects, with no terminals open in them. This is how Hord starts out. |
| Restore projects and terminals | Each terminal with what it showed, and a new shell below that in the same folder. SSH hosts connect again and AI tools start again when you open them. |

For the third choice, Hord saves what each terminal showed when you quit. That can include anything secret that was on screen. The files are in `~/.local/share/hord/history` on Linux and `~/Library/Application Support/hord/history` on macOS, only your account can read them, and closing a terminal or changing the setting deletes them.

With "Restore projects and terminals", "When Hord closes" can keep terminals running in the background instead of closing them. Those come back as they were until you restart the computer. With any other choice, terminals close when Hord closes, and any that were still running close when it opens.

"Default window position" opens the window where it was in the previous session, or always maximised or in full screen.

![The General settings](images/settings-general.png)

Quitting and closing a terminal ask you to hold the shortcut for a second, and a quick press only says so. Menus act at once. "To close a terminal" and "To close Hord" under General each choose instead to press the shortcut once, such as ⌘W, or twice. Pressed twice, the first press only says so, and a second within the system's double-click time, or at least 0.6 seconds, acts.

![Hold Cmd+W to close the terminal](images/hold-dark.png)

In a project with no terminals, press Return to open one.

## Macros

A macro runs a command for you. Add one under Macros in the settings, and choose what happens:

- **Copy output** puts what the command prints on the clipboard.
- **Copy output as a secret** does the same for passwords. Hord never shows the output, asks clipboard managers not to keep it, and clears it after 45 seconds or when Hord quits. On macOS it also stays off your other devices.
- **Type output** types it into the terminal, without Return.
- **Run in this terminal** types the command itself and presses Return.
- **Run in a new terminal** opens one for the command.

![Macros in the settings](images/settings-macros.png)

To give a macro a shortcut, open Keyboard in the settings, find "Run macro", press Return and then the new keys. Macros are also in the Commands menu and in Cmd+K.

The first three run out of sight, with your shell's settings and in the folder of the terminal that is open. A command that needs to ask you something has to do so in a window of its own, as password managers do. It is stopped after two minutes.

Several lines are typed only where the program treats them as one paste. Otherwise each line would run as it arrived, so Hord types nothing and says so.

## Status bar

The bar at the bottom shows the project and terminal, the git branch, a few shortcuts and the time. Choose what it shows, and in which order, under Appearance in the settings, on its Status bar tab, or by right-clicking it. It can also show:

- **Folder**, where the terminal is now.
- **Host**, the computer that the terminal was opened on.
- **Last command**, whether it worked, for shells that mark their commands.
- **Command**, the first line that a command of yours prints, such as a battery level or a Kubernetes context. It runs in the terminal's folder every 30 seconds, and whenever you change terminal or folder.
- **Space**, which pushes what follows it to the right.

![The status bar settings](images/settings-status-bar.png)

When there isn't room for everything, shortcuts go first and then whatever doesn't fit.

Cmd+/ hides the bar and brings it back. On Linux, use the View menu or choose a shortcut of your own. While it is hidden, messages such as "5 lines copied" appear in the corner.

## Menu bar

On Linux, the menus are in a bar at the top of the window. Turn off "Show the menu bar" under Appearance to hide it. Then press and let go of Alt on its own, and the bar appears over the terminal with the File menu open; it goes again when the menu closes. Alt held for a shortcut, such as Alt+B, leaves it hidden.

## Themes

Theme in the View menu lists Hord's own two themes and more than 1,300 others, including Catppuccin, Dracula, Gruvbox, Nord, Solarized and Tokyo Night. Type to filter. Hord shows each one as you move through the list, Return keeps it and Escape goes back.

![The list of themes, with one shown in the window behind it](images/themes.png)

Hord remembers one dark and one light theme. "Follow system" switches between them with the rest of the computer. For the most contrast, try Modus Vivendi or Modus Operandi.

A few themes have a background of middling brightness, where no text is easy to read. Hord makes its own lists and menus darker or lighter there, and leaves the terminal as the theme has it.

Transparency, under Appearance in the settings, lets what is behind the window show through. Only the backgrounds turn clear, so text stays solid. On macOS, Hord also blurs what is behind, which makes text easier to read, and you can turn that off. On Linux, blur is up to your desktop.

![A clear window that blurs what is behind it](images/clear-macos.png)

## Cursor

The Cursor tab under Appearance in the settings has the cursor's shape and colour, how it is animated, and a trail that shows where it jumped from. The preview at the bottom of the window shows the cursor as you have it, typing and then jumping about.

![The cursor settings, with the preview beneath them](images/settings-cursor.png)

- The shape applies until a program asks for its own, as vim does.
- The colour is the theme's own or one of the project colours, so it follows the theme between light and dark. A program can still set its own.
- Animate the cursor says when: when a program asks, always or never. Cursor animation says how: Blink, Fade (a soft blink), Pulse (brighter and dimmer, never off) or Glow (steady, with a halo that comes and goes).
- An animated cursor stays on while you type.
- The trail is for jumps, and typing leaves none. Smear stretches the cursor to where it was, Comet leaves a tapering streak, Sparks scatters a few, Echo leaves fading copies along the way and Ripple sends a ring out from where it lands. Trail length makes any of them last longer.

![A comet trail](images/trail-comet-dark.png)

![Sparks](images/trail-sparks-dark.png)

![An echo](images/trail-echo-dark.png)

![A ripple where the cursor lands](images/trail-ripple-dark.png)

![A smear](images/trail-smear-dark.png)

![A cursor that glows](images/glow-dark.png)

## Animations

New terminals slide in, closed ones slide away, and the output you copy lights up for a moment. None of it holds up typing or a program.

![A new terminal arriving](images/arriving-light.png)

![The output just copied is lit up](images/copied-dark.png)

Animations under Appearance turns them off. On macOS, Hord also shows none while Reduce motion is on in System Settings.

## Images

Programs can show images in the terminal through kitty's graphics protocol. `kitten icat` and `chafa` both do, animations play, and images work inside tmux once its `allow-passthrough` option is on.

![An image in the terminal](images/graphics-dark.png)

## Settings

Cmd+, opens the settings, and Escape closes them. Changes apply at once.

The window is the same on macOS and Linux, and its text is the size of your own. The arrow keys choose a page and Tab moves through it.

| Page | What is on it |
| --- | --- |
| General | What opens when Hord launches, where the window goes, and what happens to terminals when Hord closes |
| Appearance | How Hord looks, in four tabs: Theme, Cursor, Project list and Status bar |
| Behaviour | How commands are marked and ordered, and the Option key on macOS |
| Keyboard | The shortcut set and every shortcut |
| Redaction | Hiding secrets in what you copy |
| Remotes | Where the hosts you connect to are read from |
| AI Tools | The tools Hord found, and your own |
| Macros | Commands that run for you |

Appearance shows light, dark and "Follow system" as pictures in the themes you have chosen for each. Beneath its tabs is a small Hord window with your projects, a terminal and the status bar. It follows every change as you make it: the theme, the font and text size, the cursor, the project list and the status bar.

![The Appearance settings, with the preview at the bottom](images/settings-appearance.png)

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
  "transparency": 0,
  "blur": true,
  "cursor": "block",
  "cursorColour": "theme",
  "cursorBlink": "program",
  "cursorAnimation": "blink",
  "cursorTrail": "off",
  "cursorTrailLength": "short",
  "keymap": "vim",
  "keepRunning": true,
  "opens": "terminals",
  "window": "maximised",
  "closeTerminal": "double",
  "closeHord": "hold",
  "animations": true,
  "markCommands": true,
  "redact": true,
  "redactWith": "model",
  "redactModel": "llama3.2-3b",
  "hosts": [
    { "from": "ssh-config" },
    { "from": "ansible", "path": "~/ansible" },
    { "from": "command", "name": "Racks", "command": "racks list --ssh" }
  ],
  "markedHosts": ["admin@web1.example.com", "Ansible · web"],
  "showProjects": true,
  "compactProjects": false,
  "projectWidth": 13.5,
  "optionAsAlt": "left",
  "statusParts": ["terminal", "branch", "space", { "name": "Battery", "command": "battery-level", "every": 60 }, "time"],
  "macros": [{ "name": "Bank password", "command": "pass show bank", "then": "secret" }],
  "tools": [{ "name": "My agent", "command": "my-agent --chat", "icon": "tool" }],
  "keys": {
    "terminal": { "Mod+P": "search", "Mod+J": null, "F5": "macro:Bank password" },
    "command": { "x": "copy" }
  }
}
```

- `fontSize` is any size from 6 to 200. The project list, search box and bottom bar scale with it. `normalFontSize` is the size Cmd+0 goes back to.
- `theme` is `dark`, `light` or `system`. `darkTheme` and `lightTheme` name the theme for each.
- `transparency` is a percentage from 0 to 90. `blur` is for macOS.
- `cursor` is `block`, `bar`, `underline` or `outline`. `cursorColour` is `theme`, a project colour (`teal`, `orange`, `green`, `purple`, `pink`, `gold`, `blue` or `grey`) or any colour such as `#ff8800`. `cursorBlink` is `program`, `on` or `off`, and `cursorAnimation` is `blink`, `fade`, `pulse` or `glow`. `cursorTrail` is `off`, `smear`, `comet`, `sparks`, `echo` or `ripple`, and `cursorTrailLength` is `short` or `long`.
- `projectWidth` is the width of the project list, in multiples of its text size.
- `keymap` is `standard`, `vim`, `emacs` or `tmux`.
- `closeTerminal` and `closeHord` are `press`, `double` or `hold`. They take over from `holdToClose` and `holdToQuit`, which are still read when they are missing: `true` means `hold` and `false` means `press`.
- `keepRunning` counts only when `opens` is `terminals`.
- `optionAsAlt` is for macOS: `left`, `right`, `both` or `none`. Other Option keys type symbols.
- `hosts` lists sources: `ssh-config`, `known-hosts`, `ansible`, `terraform`, `tailscale`, `netbird`, `coder` or `command`.
- `markedHosts` takes what follows `ssh`, or the name of a group or source as Hord shows it.
- `statusParts` can hold `terminal`, `branch`, `folder`, `host`, `result`, `time`, `hints`, `space` and commands. `every` is in seconds.
- `showStatusBar` can be `false`.
- `newestFirst` can be `true`.
- `redact` hides secrets in what is copied, with the rules in `redaction.json`. `redactWith` is `patterns` for the rules alone or `model` to ask a local model too. `redactModel` is `llama3.2-3b` or `qwen2.5-7b` for one Hord runs, `ollama` for Ollama's smallest, or the name of an Ollama model such as `llama3.2:1b`. Without it, Hord asks the model it recommends once that is downloaded, and Ollama's smallest before that. Globs left in `redactPatterns` by older versions move into `redaction.json` when Hord writes it.
- `then` says what a macro does: `copy`, `secret`, `type`, `here` for this terminal or `open` for a new one.
- `keys` changes single shortcuts. `macro:` and a name runs that macro. `Mod` is Cmd on macOS and Ctrl+Shift on Linux, a space separates keys pressed in turn, and `null` removes a shortcut. The action names are in [standard.json](../src/app/keymaps/standard.json) and [vim.json](../src/app/keymaps/vim.json).

## Limits

- Each terminal keeps up to 128 MB of history. Once a command's first line has gone, its output can no longer be copied as a whole.
- A command typed before the previous one has finished may not be remembered.
- Hord works out from the layout when a program broke an address over several lines, and can get it wrong.
- tmux passes on marked links only if its `terminal-features` option includes `hyperlinks`.
- Programs can copy to your clipboard while their terminal is in front of you, but they can never read it.
- An emoji made of several, such as a family, counts as one character, as in Ghostty. zsh and the bash that comes with macOS count it as more, so a command line with one in it can look wrong while you type.
