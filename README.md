# Hord

A keyboard-first terminal for macOS and Linux that remembers where you ran each command, so you can jump back to it and copy its output. It works in any SSH session, with nothing installed on the server.

![Hord showing two projects, with one command and its output highlighted](docs/images/command-dark.png)

- Jump between commands and copy their output from the keyboard, with standard, Vim, Emacs or tmux shortcuts.
- Open links with a click or from the keyboard, even when they go over several lines.
- Keep the newest command at the top of the window, if you like it that way round.
- Group terminals into coloured projects, and split the window between several.
- Run macros from your own shortcuts, such as one that copies a password.
- Put what you like in the status bar, such as the git branch, the time or the output of a command.
- Choose from more than 1,300 themes, and set the cursor, transparency and blur.
- Open hosts from the lists you choose: SSH config, known hosts, Ansible, Terraform, Tailscale, NetBird, Coder or a command of your own.
- Run Claude Code, Codex and other AI tools as terminals, and see which one is waiting for you.
- Come back to your projects, with each terminal's earlier output if you want it, or leave terminals running when the window closes.
- See pictures through the kitty graphics protocol.

The [guide](docs/guide.md) covers everything. Hord is in early development.

## Build

You need CMake 3.28, a C++20 compiler, Qt 6.8 with Qt Quick, libpng and curl.

```bash
scripts/libghostty.sh
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build -j4 --output-on-failure
open build/Hord.app   # on macOS
build/hord            # on Linux
```

## Develop

```bash
scripts/dev
```

This opens Hord Dev, a separate copy with its own settings and terminals, so it can sit beside the installed one. Changes to the QML appear in the open window when you save them. Changes to the C++ are built in the background, and Cmd+Shift+U (Ctrl+Shift+U on Linux) then swaps in the new build while your terminals carry on.

The compiled shaders are in the repository. After changing one in `src/app/shaders`, compile it again with Qt's `qsb`:

```bash
for s in src/app/shaders/quads.{vert,frag}; do qsb --glsl '100 es,120,150' --hlsl 50 --msl 12 -o $s.qsb $s; done
```

## Licence

MIT. The terminal engine is [libghostty-vt](https://ghostty.org), also MIT. The themes come from [iTerm2 Color Schemes](https://github.com/mbadolato/iTerm2-Color-Schemes), under [its licence](src/app/themes/LICENSE).
