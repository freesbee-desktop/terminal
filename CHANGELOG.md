# Changelog

All notable changes to Freesbee Terminal are documented here.

Entry prefixes: **New** (new feature), **Feat** (improvement to an existing
feature), **Fix** (bug fix), **Break** (breaking change), **Docs**, **Build**.

## Unreleased

- **Build** Built as C++20 (C++17 before), the standard Freesbee and its
  apps follow

## 0.45.0 — First public release

- **New** Native Freesbee terminal emulator built on `Freesbee.UI` (Qt 6 +
  Mahina), `libvterm`, and POSIX PTY (`forkpty`)
- **New** Backend-agnostic `TerminalEngine` C++ interface, ready to swap in
  alternative VT engines such as `libghostty-vt` in the future
- **New** 16/256/TrueColor (24-bit) rendering with `JetBrains Mono`, Freesbee
  light and dark palettes, 10,000-line scrollback buffer, and OSC 0/2 window
  titles
- **New** Auto-hiding tab bar (hidden with one tab, appears with two or more),
  mouse selection (character, word, line), clipboard copy/paste (`Ctrl+Shift+C`
  / `Ctrl+Shift+V` and middle click), bracketed paste, and zoom (`Ctrl+` /
  `Ctrl-` / `Ctrl+0`)
- **New** Menus for Freesbee's top bar, `F1` offline Help (`en` and `pt_BR`),
  Brazilian Portuguese UI translation, About dialog, `--demo` mode, and FreeBSD
  CI
