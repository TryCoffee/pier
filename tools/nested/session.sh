#!/bin/bash
# Pier test tool: an isolated nested KWin session driven line by line (see README, "Testing without
# touching the desktop"). Run it in the background, then send lines with send.sh; `quit` ends it.
# usage: tools/nested/session.sh RUN_DIR [WIDTH HEIGHT]
# Inside a line: $FI (fakeinput.py on this session), shot NAME / activeshot NAME (PNG in RUN_DIR),
# $H = RUN_DIR, cwd = the build dir. Pier and every app run on a COPY of the config (RUN_DIR/config).
set -euo pipefail
H=$(realpath -m "${1:?run dir}")
W=${2:-1600}
HT=${3:-900}
HERE=$(dirname "$(realpath "$0")")
BUILD=$(realpath "$HERE/../../build")
if [ -e "$H" ]; then echo "$H exists: use a fresh run dir" >&2; exit 1; fi
mkdir -p "$H/config" "$H/state" "$H/cache"
cp -a ~/.config/kdeglobals ~/.config/kwinrc ~/.config/pierrc ~/.config/kdedefaults "$H/config/" 2>/dev/null || true
# a session bus that cannot start services: else portals and kactivitymanagerd start inside the test
# and crash at teardown (crash dumps and DrKonqi notices on the real desktop)
grep -v standard_session_servicedirs /usr/share/dbus-1/session.conf > "$H/noactivate.conf"
python3 -m pywayland.scanner -i /usr/share/plasma-wayland-protocols/fake-input.xml -o "$H/proto" >/dev/null 2>&1
mkfifo "$H/ctl" "$H/ack"
cat > "$H/loop.sh" <<EOF
#!/bin/bash
export XDG_CONFIG_HOME="$H/config" XDG_CONFIG_DIRS="$H/config/kdedefaults:/etc/xdg" QT_FORCE_STDERR_LOGGING=1
export H="$H" PIER_FI_PROTO="$H/proto" PIER_NESTED_RUN="$H"
export FI="$HERE/fakeinput.py \$WAYLAND_DISPLAY"
shot() { spectacle -b -n -f -o "$H/\$1.png" >/dev/null 2>&1; }
activeshot() { spectacle -b -n -a -o "$H/\$1.png" >/dev/null 2>&1; }
# Everything started in here carries PIER_NESTED_RUN=RUN_DIR (KWin and the bus do not: they must
# outlive this loop): end exactly those processes, by environment, not by name (the real dock is
# also called pier).
cleanup() {
  for e in /proc/[0-9]*/environ; do
    p=\${e#/proc/}; p=\${p%/environ}
    [ "\$p" = "\$\$" ] && continue
    if tr '\0' '\n' 2>/dev/null < "\$e" | grep -qxF "PIER_NESTED_RUN=$H"; then kill "\$p" 2>/dev/null || true; fi
  done
}
# One injector for the whole session: it keeps the seat's only pointer device present. Without it
# each injector run adds and removes that device, Qt drops its wl_pointer every time and the dock's
# Leave is discarded: a "stuck" hover that is only the test's doing (2026-12-04).
\$FI hold > "$H/keeper.log" 2>&1 &
cd "$BUILD"
while true; do
  read -r line < "$H/ctl" || continue
  if [ "\$line" = quit ]; then cleanup; echo ok > "$H/ack"; break; fi
  eval "\$line" >> "$H/cmd.log" 2>&1
  echo ok > "$H/ack"
done
EOF
chmod +x "$H/loop.sh"
# KWin itself also runs on the private config/state/cache: it hosts the global-shortcut service and
# would otherwise rewrite the real ~/.config/kglobalshortcutsrc (default key order),
# ~/.local/state/kglobalshortcutsstaterc and ~/.config/kwinoutputconfig.json (the monitor layout).
env -u XDG_SESSION_ID -u WAYLAND_DISPLAY -u DISPLAY \
  XDG_CONFIG_HOME="$H/config" XDG_STATE_HOME="$H/state" XDG_CACHE_HOME="$H/cache" \
  timeout 3600 dbus-run-session --config-file="$H/noactivate.conf" -- \
  env KWIN_WAYLAND_NO_PERMISSION_CHECKS=1 QT_FORCE_STDERR_LOGGING=1 kwin_wayland --virtual --no-lockscreen \
  --socket "pier-test-$$" --width "$W" --height "$HT" --exit-with-session "$H/loop.sh" > "$H/kwin.log" 2>&1
