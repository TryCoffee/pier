# Pier

A macOS-style dock for KDE Plasma 6 on Wayland, written in C++ (Qt 6 and KDE Frameworks). Smooth
magnification that does not shake, KDE's own task model underneath, a dock that slides away from
windows, and a settings window that applies changes while you drag.

![Pier on the Archipelago wallpaper](docs/desktop.jpg)

![Magnification](docs/dock-hover.png)

## Why it doesn't shake

Dock widgets that shake usually measure the cursor against icons that their own zoom has just resized,
so every frame's zoom moves the thing it measures against: a feedback loop. Pier measures the cursor
against the **rest** layout, which the zoom never moves, and computes the zoomed layout as a closed-form
function of (cursor, hover amount). `src/zoommath.h` has the derivation:

    X(r) = restLeft + r·pitch + iconSize·k·(G(r − u) − R/2)

The tests prove the properties that matter (`build/test_layout`):

- idle is the rest layout, exactly, and leaving the dock returns to it exactly;
- the point under the cursor never moves, and icons never overlap;
- **a cursor sweeping right never moves any icon right** (217 frames at 144 Hz with 1000 Hz pointer
  events: zero reversals, largest per-frame step 1.96 px);
- entering and leaving: largest per-frame step 2.90 px (a spring, no overshoot);
- apps that appear grow in, apps that go shrink out, and window title changes don't wake the frame loop.

Other causes of stutter are avoided too: icons are rasterised once at full size and scaled on the GPU,
positions are never rounded, and the frame loop stops completely when the dock is idle (0 % CPU).

## Features

- **Pinned and running apps** from KDE's own task model (`TaskManager::TasksModel`, the one Plasma's
  task manager uses): a running pinned app keeps its slot, unpinned running apps appear after a divider,
  Trash at the end (Open, Empty Trash).
- **Click** to launch, raise, or minimise the active window; with several windows, click cycles them.
  **Middle click:** new window. **Right click:** New Window, Keep in Dock / Remove from Dock, Close,
  Dock Settings. **Drag** a pinned icon sideways to reorder.
- Launch bounce, attention bounce, running dots, name labels.
- **Glass shelf:** coloured from the Plasma colour scheme, KWin blur behind the shelf only. Clicks outside
  the shelf and icons fall through to the windows below.
- **Dodges windows** (default): slides away when a window covers the dock's spot on this screen, desktop
  and activity; comes back when the spot is free or when you push the pointer against the bottom edge;
  stays up while its menu is open, during a drag, or while an app wants attention. Or **always visible**,
  with maximised windows stopping above it.
- **Survives monitors dropping off** (DisplayPort power saving, replugs): it puts itself back once the
  outputs settle, on the monitor you chose or the primary one.
- **Follows icon theme switches** live, and tells KWin where its icons are for minimise animations.

## Settings

![Settings window](docs/settings-window.jpg)

Right-click the dock and choose *Dock Settings*, open *Dock Settings* from the app menu, or run
`pier --settings`. Icon size, magnification, zoom spread, spacing, shelf opacity, padding and gap,
visibility and monitor. Changes apply while you drag. *Reset to Defaults* keeps your monitor and your
pinned apps.

Everything lives in `~/.config/pierrc`, group `[General]`: `launchers` (written when you pin, unpin or
reorder), `iconSize` 48, `maxScale` 1.8, `reach` 2.6 (icons), `spacing` 6, `capsulePadding` 7,
`bottomMargin` 6, `shelfOpacity` 0.58, `screen` (an output name such as `DP-1`; empty = the primary
monitor), `noGrouping` (app ids whose windows are never grouped), `visibility` (`dodge` or `always`).
Values are clamped on load, so a bad hand edit can't break the layout. A hand edit applies live when
written with `--notify` (`kwriteconfig6 --file pierrc --group General --key iconSize --notify 56`),
otherwise after a restart.

## Install

Requirements (Arch package names): `cmake`, `qt6-base`, `qt6-declarative`, `kconfig`, `kwindowsystem`,
`kio`, `kirigami`, `qqc2-desktop-style`, `layer-shell-qt`, `plasma-workspace` (for the task model).
Tested with Plasma 6.8 on Wayland.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build && build/test_layout && build/test_settings
cmake --install build
```

This installs `~/.local/bin/pier` and two desktop files in `~/.local/share/applications` (the dock
itself, hidden, and *Dock Settings*). Start it with your session and restart it if it crashes:

```sh
install -Dm644 packaging/pier.service ~/.config/systemd/user/pier.service
systemctl --user enable --now pier.service
```

Logs: `journalctl --user -u pier`. Pier goes well with the
[Archipelago theme](https://github.com/TryCoffee/archipelago-kde), whose top bar it complements.

Harmless log lines: `Could not resolve property: f` is Qt SVG reading an inline stylesheet in an
icon theme's SVG; `Failed to register with host portal` is the desktop portal; Pier uses no portal
features.

## Testing without touching the desktop

Everything runs in a nested KWin with its own session bus, on a copy of your config. `tools/nested/`:

```sh
tools/nested/session.sh RUN_DIR &        # nested KWin (1600x900), config copy, command loop
tools/nested/send.sh RUN_DIR './pier --screen Virtual-0 > $H/pier.log 2>&1 & sleep 3'
tools/nested/send.sh RUN_DIR '$FI m:700,862 w:0.8 r w:1; shot menu'   # move, right click, PNG
tools/nested/send.sh RUN_DIR quit        # ends every process started inside (matched by its config dir)
```

`$FI` is `fakeinput.py` (KWin's fake-input protocol: moves, clicks, drags, keys); `shot` and
`activeshot` save screenshots to RUN_DIR. Look at a shot, read coordinates off it, send the next line.
Traps it handles:

- **One injector for the whole session.** In the nested session the injector's device is the only
  pointer device. If each injector run added and removed it, Qt would drop its `wl_pointer` every time
  and the dock's Leave event would be discarded: a hover that looks stuck but is only the test.
  `WAYLAND_DEBUG=client` on the dock shows it: a new `wl_pointer#N` per run, then
  `discarded wl_pointer#N.leave`.
- **A session bus without service activation:** otherwise portals and kactivitymanagerd start inside
  the test and abort at teardown, which leaves crash reports on the real desktop.
- **KWin itself on private config, state and cache folders.** KWin hosts the global-shortcut service:
  on your real folders a test KWin rewrites `~/.config/kglobalshortcutsrc` (your shortcuts, in KWin's
  default order) and `~/.config/kwinoutputconfig.json` (your monitor layout). On your real session bus
  it would even switch your desktop's KWin shortcuts off when it exits.
- Qt logs to the journal when stderr isn't a terminal: `QT_FORCE_STDERR_LOGGING=1` (set by the session).
  `QT_LOGGING_RULES='qt.qpa.wayland.input=true;qt.quick.hover.trace=true'` traces enter, leave and hover.

Scripted runs without input: `pier --demo DIR` replaces the pointer with a sweep and saves frames plus
every frame's geometry (`frames.json`); `pier --demo-dodge DIR` logs hide and show per frame. Output loss:
`kwin_wayland --output-count 2` plus `kscreen-doctor output.<name>.disable` / `.enable`.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE).
