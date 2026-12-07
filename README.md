# Pier

A macOS-style dock for KDE Plasma 6 on Wayland, written in C++ (Qt 6 and KDE Frameworks). Smooth
magnification that does not shake, KDE's own task model underneath, a dock that slides away from
windows, a *True Glass* shelf (liquid glass, drawn by a small KWin effect that comes with it), and a
settings window that applies changes while you drag.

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
- **Two shelf styles:** *Frosted*, coloured from the Plasma colour scheme with KWin's blur behind the
  shelf only, or [*True Glass*](#true-glass). Clicks outside the shelf and icons fall through to the
  windows below.
- **Dodges windows** (default): slides away when a window covers the dock's spot on this screen, desktop
  and activity; comes back when the spot is free or when you push the pointer against the bottom edge;
  stays up while its menu is open, during a drag, or while an app wants attention. Or **always visible**,
  with maximised windows stopping above it.
- **Survives monitors dropping off** (DisplayPort power saving, replugs): it puts itself back once the
  outputs settle, on the monitor you chose or the primary one.
- **Follows icon theme switches** live, and tells KWin where its icons are for minimise animations.

## True Glass

![The same dock, Frosted and True Glass](docs/true-glass.png)

Liquid glass for the shelf: the desktop bends at its rounded edges (with a touch of colour separation),
the middle stays clear under a light blur, and a specular line runs along the rim, brightest where it
faces the light. Choose it in Dock Settings under *Shelf*, *Style*.

A Wayland app never sees what is behind its own window, so the dock can't bend its backdrop itself; the
compositor can. `effect/` is a small KWin effect, *Pier True Glass*, and Pier tells it over D-Bus where
the shelf is. It draws behind the dock's own surface only: not behind its menus, tooltips or dialogs,
and not behind any other app. While the effect isn't running the shelf stays Frosted, and the dock
switches by itself when the effect is turned on or off in *System Settings*, *Desktop Effects*.

The glass follows the shelf through the zoom and the slide: in a measured sweep, 108 of 109 shelf
updates reached KWin within 2 ms of the dock frame they belong to.

KWin only loads an effect built for its exact version. After a KWin update it skips this one (with a
line in the journal) and the shelf is Frosted until you install the matching package, or rebuild it.
See [Install](#install).

## Settings

![Settings window](docs/settings-window.jpg)

Right-click the dock and choose *Dock Settings*, open *Dock Settings* from the app menu, or run
`pier --settings`. Icon size, magnification, zoom spread, spacing, shelf opacity, padding and gap,
visibility and monitor. Changes apply while you drag. *Reset to Defaults* keeps your monitor and your
pinned apps.

Everything lives in `~/.config/pierrc`, group `[General]`: `launchers` (written when you pin, unpin or
reorder), `iconSize` 48, `maxScale` 1.8, `reach` 2.6 (icons), `spacing` 6, `capsulePadding` 7,
`bottomMargin` 6, `shelfOpacity` 0.58 (with True Glass: how strongly the glass is tinted),
`shelfStyle` (`frosted` or `glass`), `screen` (an output name such as `DP-1`; empty = the primary
monitor), `noGrouping` (app ids whose windows are never grouped), `visibility` (`dodge` or `always`).
Values are clamped on load, so a bad hand edit can't break the layout. A hand edit applies live when
written with `--notify` (`kwriteconfig6 --file pierrc --group General --key iconSize --notify 56`),
otherwise after a restart.

## Install

Packages for **Arch Linux** (also CachyOS, EndeavourOS) and **Fedora 44 and 45**, x86-64, are on the
[latest release](https://github.com/TryCoffee/pier/releases/latest). Download `pier-dock` for your
system and, if you want True Glass, the `pier-dock-trueglass` with your KWin version in its name
(`kwin_wayland --version`). Then:

```sh
sudo pacman -U ~/Downloads/pier-dock-*-x86_64.pkg.tar.zst               # Arch
sudo dnf install ~/Downloads/pier-dock-*.fc$(rpm -E %fedora).x86_64.rpm  # Fedora
```

and start the dock, now and with every session:

```sh
systemctl --user enable --now pier
```

KWin picks True Glass up at the next login; then choose it in Dock Settings under *Shelf*, *Style*.

**Updates.** There is no package repository, so new versions come from the release page too:

- *True Glass* needs a new package after every KWin update, even a small one (6.8.3 to 6.8.4). They are
  built automatically, usually within a day of your distribution's update. Until you install it the shelf
  is simply Frosted.
- *The dock* works with every release of the Plasma series it was built for (6.8.x). On a newer series it
  does not start and a notification says it needs an update.

Neither ever holds back a system update. To remove Pier: `systemctl --user disable --now pier`, then
remove the packages (`pier-dock`, `pier-dock-trueglass`).

The packages are called `pier-dock` because `pier` in the AUR is another program.

### Build from source

Requirements (Arch package names): `cmake`, `qt6-base`, `qt6-declarative`, `kconfig`, `kitemmodels`,
`kwindowsystem`, `kio`, `kirigami`, `qqc2-desktop-style`, `layer-shell-qt`, `plasma-workspace` (for the
task model), and for True Glass `kwin`, `extra-cmake-modules`, `vulkan-headers` and `vulkan-icd-loader`
(KWin's CMake files ask for them). Needs Plasma 6.8 on Wayland.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build && build/test_layout && build/test_settings
cmake --install build
systemctl --user daemon-reload && systemctl --user enable --now pier
```

This installs `~/.local/bin/pier`, its user service and two desktop files (the dock itself, hidden, and
*Dock Settings*). Rebuild it after an update to a new Plasma series.

**True Glass** is built along with the dock whenever KWin's development files are found
(`-DPIER_TRUEGLASS=OFF` skips it). KWin loads effects from Qt's plugin folder, so with a `~/.local`
prefix install the effect there yourself and load it, no logout needed:

```sh
sudo install -Dm755 build/effect/pier_trueglass.so /usr/lib/qt6/plugins/kwin/effects/plugins/pier_trueglass.so
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect pier_trueglass
```

(Fedora: `/usr/lib64/qt6/...` and `qdbus-qt6`.) Repeat after every KWin update, `cmake --build build`
first. To remove it: delete the file, then
`qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect pier_trueglass`.

**Going from your own build to the packages:** remove `~/.local/bin/pier`,
`~/.local/share/applications/pier.desktop`, `pier-settings.desktop` next to it and any `pier.service`
in `~/.config/systemd/user` or `~/.local/share/systemd/user`; they take precedence over the packages'.
Your settings in `~/.config/pierrc` stay.

### Build the packages

`packaging/linux/build.sh arch` (or `fedora:44`, `fedora:45`) builds both packages in a fresh container
into `dist/`, and `packaging/linux/smoke-test.sh arch dist` installs them on another one and starts the
dock. Only docker is needed.

### Notes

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
- Qt logs to the journal when stderr isn't a terminal: `QT_FORCE_STDERR_LOGGING=1` (set by the session,
  for KWin too, so `RUN_DIR/kwin.log` has the test KWin's own lines, effects included).
- **True Glass in the test KWin:** put the built effect in a folder of its own as
  `kwin/effects/plugins/pier_trueglass.so` and start the session with `QT_PLUGIN_PATH` pointing at that
  folder. The effect is on by default, so it loads with the test KWin; your real KWin never sees it.
  `QT_LOGGING_RULES='qt.qpa.wayland.input=true;qt.quick.hover.trace=true'` traces enter, leave and hover.

Scripted runs without input: `pier --demo DIR` replaces the pointer with a sweep and saves frames plus
every frame's geometry (`frames.json`); `pier --demo-dodge DIR` logs hide and show per frame. Output loss:
`kwin_wayland --output-count 2` plus `kscreen-doctor output.<name>.disable` / `.enable`.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). The blur shaders in `effect/shaders` come from KWin
(GPL-2.0-or-later); the refraction in `glass.frag` follows the approach of
[Better Blur DX](https://github.com/xarblu/kwin-effects-better-blur-dx)'s refraction pass (GPL-3.0). The True Glass screenshot uses the *Colorful Cups* wallpaper by Dmitri Popov, from
KDE Plasma (LGPL-3.0).
