# Security

## Reporting a problem

Please do not report security problems in public issues or pull requests.
Write to **security@freesbee.dev** instead, with what you found, how to
reproduce it, and the Terminal version or commit. You will get an answer within
a week. Once a fix is out, the problem is described in the release notes, with
credit to you if you want it.

Freesbee is a one-person project for now: there is no bug bounty.

## Supported versions

Only the latest release, and the `main` branch, get security fixes.

## Threat model and boundaries

`freesbee-terminal` runs as an unprivileged user application and spawns the
user's own shell inside a standard POSIX pseudo-terminal (`forkpty`).

- **No remote network access:** Terminal makes no network requests of its own.
- **Escape sequence handling:** VT parsing is delegated to `libvterm`. Window
  titles received through OSC 0/2 are accumulated per tab, stripped of control
  characters, truncated to 200 characters, and rendered strictly as
  `Text.PlainText` in the UI (never RichText/HTML).
- **Clipboard and paste safety:** OSC 52 clipboard writes from programs inside
  the terminal are not enabled. Pasted text is bounded to 1 MiB, stripped of
  `ESC` (`U+001B`) and C1 CSI (`U+009B`) to prevent bracketed-paste breakout
  and escape injection, and wrapped with bracketed paste (`CSI ? 2004 h`) when
  requested by the running program.
- **Process isolation:** child shells and `-e` commands are started directly
  with `execvp()` (no intermediate `/bin/sh -c` wrapper), signal masks and
  handlers are reset, PTY master file descriptors are marked `FD_CLOEXEC`, and
  inherited descriptors `>= 3` are closed before `execvp()` (`closefrom(3)` on
  FreeBSD).
- **External links:** the About dialog opens links strictly over `https://`.
