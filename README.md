# Terminal

> A fast, simple terminal emulator for the Freesbee desktop.

Terminal (`freesbee-terminal`) is the native terminal app for
[Freesbee](https://github.com/freesbee-desktop/freesbee) on FreeBSD.

It aims to be small, predictable, and native to the desktop rather than a
kitchen-sink terminal: real VT220/xterm emulation powered by `libvterm`, tabs
that stay out of the way until you open a second one, `JetBrains Mono` from
Mahina, and colors that follow Freesbee's light and dark themes.

The VT backend sits behind a small internal `TerminalEngine` interface so a
different emulator (such as `libghostty-vt`) can be swapped in later without
rewriting the PTY handling or the UI.

## Development status

Early. Shell sessions over POSIX PTY (`forkpty`), 256/TrueColor rendering,
10,000-line scrollback, mouse selection, clipboard copy/paste, tabs, zoom,
Brazilian Portuguese translations, and `F1` Help are implemented.

![Freesbee Terminal in dark mode](docs/screenshots/terminal.png)

## Layout

```
terminal/
├── CMakeLists.txt              # Qt 6, FreesbeeUI, libvterm
├── freesbee-terminal.desktop   # desktop entry for the app grid
├── assets/icons/               # app icon (freesbee-terminal.svg)
├── src/
│   ├── main.cpp                # CLI options (--demo, --dark, --workdir, -e)
│   ├── engine/
│   │   ├── terminal_engine.h   # backend-agnostic VT interface
│   │   ├── vterm_engine.h/.cpp # libvterm implementation + scrollback ring buffer
│   │   └── pty_process.h/.cpp  # POSIX/FreeBSD PTY process (forkpty + QSocketNotifier)
│   ├── terminal_item.h/.cpp    # QQuickPaintedItem surface (rendering, selection, input)
│   └── terminal_controller.*   # app metadata and safe URL launcher for QML
├── qml/                        # Freesbee.UI views (auto-hiding tabs, About dialog)
├── translations/               # Qt Linguist .ts files (starting with pt_BR)
├── docs/help/                  # offline Help pages opened with F1 (en, pt_BR)
├── docs/screenshots/           # screenshots for the README
├── tools/ci/                   # offscreen smoke test run by CI
└── tests/                      # unit tests for VTermEngine and the PTY (real child processes)
```

## Dependencies (FreeBSD)

```sh
pkg install cmake ninja git pkgconf qt6-base qt6-declarative qt6-tools libvterm
```

`qt6-tools` is optional and only needed to compile translations. If `libvterm`
is not installed on the build host, CMake fetches and builds `libvterm` v0.3.3
statically (requires `perl`).

CMake fetches `FreesbeeUI` (and Mahina) automatically via FetchContent. To
build against local checkouts, pass
`-DFETCHCONTENT_SOURCE_DIR_FREESBEE=/path/to/freesbee` and
`-DFETCHCONTENT_SOURCE_DIR_MAHINA=/path/to/mahina`.

## Building

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## Running

```sh
./build/freesbee-terminal                      # start your default $SHELL
./build/freesbee-terminal --workdir /tmp       # start in a specific directory
./build/freesbee-terminal -e htop              # run a command directly
./build/freesbee-terminal --demo --dark        # offline demo screen (for CI/screenshots)
```

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Security

> [!IMPORTANT]
> Do not report security problems in public issues: please report them directly
> to security@freesbee.dev. See [SECURITY.md](SECURITY.md) for details.

## License

BSD-2-Clause. See [LICENSE](LICENSE).
