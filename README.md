# Hord

A keyboard-first terminal for macOS and Linux that remembers where you ran each command, so you can jump back to it and copy its output. It works in any SSH session, with nothing installed on the server.

Hord is in early development and has no window yet.

## Build

You need CMake 3.28, a C++20 compiler, libpng and curl.

```bash
scripts/libghostty.sh
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build --output-on-failure
```

## Licence

MIT. The terminal engine is [libghostty-vt](https://ghostty.org), also MIT.
