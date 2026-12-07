#!/bin/bash
# The checks of smoke-test.sh, inside a fresh container: /pkg = packages, /t = this folder, /out = results.
set -u
fail=0
ok() { echo "PASS  $1"; }
bad() { echo "FAIL  $1"; fail=1; }

if [ "${1:-}" = session ]; then # started by KWin, as the new user
    export QT_FORCE_STDERR_LOGGING=1
    qd=$(command -v qdbus6 || command -v qdbus-qt6)
    shot() { spectacle -b -n -f -o "/tmp/r/$1.png" >/dev/null 2>&1; sleep 1; }
    konsole >/dev/null 2>&1 & sleep 4
    shot without
    /usr/bin/pier >/tmp/r/pier.log 2>&1 & dock=$!
    sleep 8; shot frosted
    kwriteconfig6 --file pierrc --group General --key shelfStyle --notify glass; sleep 4; shot glass
    /usr/bin/pier --settings >/tmp/r/settings.log 2>&1 & sleep 5; shot settings
    $qd org.kde.KWin /KWin supportInformation > /tmp/r/support.txt
    $qd org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded pier_trueglass > /tmp/r/effect.txt
    kill -0 $dock 2>/dev/null && touch /tmp/r/dock-alive
    kill $dock
    exit 0
fi

. /etc/os-release
extra="spectacle konsole dolphin"
case $ID in
fedora)
    tag=fedora$VERSION_ID; rel=fc$VERSION_ID.x86_64.rpm
    install() { dnf -y -q install "$@"; }
    extra="$extra systemsettings dbus-daemon google-noto-sans-fonts breeze-icon-theme ImageMagick"
    remove() { dnf -y -q remove "$@"; }
    kwin() { rpm -q --qf '%{version}' kwin; } ;;
arch)
    tag=arch; rel=x86_64.pkg.tar.zst
    rm -f /usr/lib/libGLX_indirect.so.0 # from the NVIDIA container toolkit, if any: Mesa's package owns it
    pacman -Syu --noconfirm >/tmp/update.log 2>&1 || { tail -20 /tmp/update.log; exit 1; }
    install() { case $1 in /*) pacman -U --noconfirm "$@" ;; *) pacman -S --noconfirm --needed "$@" ;; esac; }
    extra="$extra systemsettings dbus noto-fonts breeze-icons imagemagick"
    remove() { pacman -R --noconfirm "$@"; }
    kwin() { pacman -Q kwin | sed -E 's/^kwin (.*)-[^-]*$/\1/'; } ;;
*)  echo "unknown distribution $ID" >&2; exit 64 ;;
esac
first() { for f in "$@"; do [ -f "$f" ] && echo "$f" && return; done; }
dock=$(first /pkg/pier-dock-[0-9]*"$rel" /pkg/released/pier-dock-[0-9]*"$rel")
glass=$(first /pkg/pier-dock-trueglass-*"$rel")
[ -n "$dock" ] || { echo "no pier-dock package for $tag in /pkg" >&2; exit 64; }

# shellcheck disable=SC2086
install $extra >/tmp/extra.log 2>&1 || { tail -20 /tmp/extra.log; exit 1; }
# shellcheck disable=SC2086
install $dock $glass >/tmp/install.log 2>&1 && ok "installs on $PRETTY_NAME: $(basename "$dock") $(basename "$glass")" \
    || { tail -20 /tmp/install.log; bad "installation"; exit 1; }

effect=$(first /usr/lib64/qt6/plugins/kwin/effects/plugins/pier_trueglass.so /usr/lib/qt6/plugins/kwin/effects/plugins/pier_trueglass.so)
for f in /usr/bin/pier $effect; do
    if ldd "$f" | grep -q 'not found'; then bad "$f: missing libraries"; else ok "$f: all libraries found"; fi
done
grep -q 'PRIVATE_API' /usr/bin/pier && bad "the dock uses Qt's private API" || ok "the dock stays off Qt's private API"
grep -qx 'ExecStart=/usr/bin/pier' /usr/lib/systemd/user/pier.service && ok "user service starts the installed dock" || bad "user service"
if [ -n "$glass" ]; then
    grep -qa "EffectPluginFactory$(kwin)" "$effect" && ok "True Glass is built for this KWin ($(kwin))" || bad "True Glass is not built for KWin $(kwin)"
fi

useradd -m alex; mkdir -p /run/user/1000 /tmp/r; chown alex /run/user/1000 /tmp/r; chmod 700 /run/user/1000
as_alex() {
    runuser -u alex -- env HOME=/home/alex USER=alex XDG_RUNTIME_DIR=/run/user/1000 LANG=C.UTF-8 QT_FORCE_STDERR_LOGGING=1 \
        XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=6 "$@"
}
# how many pixels of the region differ visibly between two screenshots
changed() {
    magick "$1.png[$3]" "$2.png[$3]" -compose difference -composite -alpha off -colorspace gray -threshold 2% -format '%[fx:round(mean*w*h)]' info:
}
cd /tmp/r || exit 1
if ls /dev/dri/renderD* >/dev/null 2>&1; then
    # NVIDIA's container toolkit puts its GBM backend where the host has it
    [ -e /usr/lib/gbm/nvidia-drm_gbm.so ] && [ -d /usr/lib64/gbm ] && [ ! -e /usr/lib64/gbm/nvidia-drm_gbm.so ] \
        && ln -s /usr/lib/gbm/nvidia-drm_gbm.so /usr/lib64/gbm/
    printf '#!/bin/sh\nexec bash /t/smoke-in-container.sh session\n' >/tmp/session.sh; chmod 755 /tmp/session.sh # KWin takes no arguments here
    as_alex timeout 150 dbus-run-session -- kwin_wayland --virtual --no-lockscreen --width 1600 --height 900 --socket pier-smoke \
        --exit-with-session /tmp/session.sh >/tmp/r/kwin.log 2>&1
    renderer=$(sed -n 's/^OpenGL renderer string: //p' support.txt | head -1)
    [ -f dock-alive ] && ok "the dock runs (KWin renders with: ${renderer:-?})" || { bad "the dock does not run"; cat pier.log; tail -20 kwin.log; }
    strip=700x110+450+790 # bottom centre, where the dock is
    n=$(changed without frosted "$strip"); [ "${n:-0}" -gt 5000 ] && ok "the dock is on screen ($n pixels)" || bad "the dock is not on screen ($n pixels)"
    if [ -n "$glass" ]; then
        [ "$(cat effect.txt)" = true ] && grep -q 'True Glass effect found' pier.log && ok "KWin runs True Glass and the dock uses it" || bad "True Glass does not run"
        n=$(changed frosted glass "$strip"); [ "${n:-0}" -gt 5000 ] && ok "the shelf turns to glass ($n pixels)" || bad "the shelf does not change ($n pixels)"
    fi
    n=$(changed glass settings 700x500+450+150)
    [ "${n:-0}" -gt 50000 ] && ok "Dock Settings opens" || { bad "Dock Settings does not open"; cat settings.log; }
else
    echo "NOTE  no GPU: KWin does not start, so this only checks that the programs start and stay up"
    # off screen there is no named output: the dock loads everything, then waits for a monitor
    as_alex env QT_QPA_PLATFORM=offscreen timeout 10 dbus-run-session -- /usr/bin/pier >pier.log 2>&1
    [ $? = 124 ] && grep -q 'waiting for one' pier.log && ok "the dock starts and waits for a monitor" || { bad "the dock does not start"; cat pier.log; }
    as_alex env QT_QPA_PLATFORM=offscreen timeout 8 dbus-run-session -- /usr/bin/pier --settings >settings.log 2>&1
    [ $? = 124 ] && ! grep -qE 'is not installed|is not a type|failed to load' settings.log && ok "Dock Settings starts off screen" || { bad "Dock Settings does not start"; cat settings.log; }
fi
for f in frosted glass settings; do [ -f $f.png ] && cp $f.png "/out/$tag-$f.png"; done
for f in pier kwin; do [ -f $f.log ] && cp $f.log "/out/$tag-$f.log"; done

remove pier-dock ${glass:+pier-dock-trueglass} >/tmp/remove.log 2>&1 || { tail -20 /tmp/remove.log; bad "removal"; }
[ ! -e /usr/bin/pier ] && [ ! -e /usr/lib/systemd/user/pier.service ] && [ ! -e "${effect:-/nonexistent}" ] && ok "removal removes it all" || bad "files left after removal"
chown "$OWNER" /out/"$tag"-*
exit $fail
