#!/bin/sh
# Runs inside a fresh container (see build.sh): /work = source archive and packaging (read-only),
# /out = where the packages go.   build-in-container.sh arch|fedora VERSION PACKAGE...
set -eu
distro=$1; version=$2; shift 2
case $distro in
arch)
    pacman -Syu --noconfirm --needed base-devel >/dev/null
    useradd -m builder                      # makepkg refuses to run as root
    echo 'OPTIONS+=(!debug)' >> /etc/makepkg.conf
    echo 'builder ALL=(ALL) NOPASSWD: /usr/bin/pacman' > /etc/sudoers.d/builder
    for p in "$@"; do
        install -d -o builder "/build/$p"
        cp "/work/arch/$p/PKGBUILD" "/work/pier-$version.tar.gz" "/build/$p/"
        chown -R builder "/build/$p"
        (cd "/build/$p" && su builder -c 'makepkg --syncdeps --noconfirm')
        install -o "${OWNER%:*}" -g "${OWNER#*:}" -m 644 "/build/$p"/*.pkg.tar.zst /out/
    done ;;
fedora)
    dnf -y -q upgrade --refresh
    dnf -y -q install rpm-build 'dnf5-command(builddep)'
    for p in "$@"; do
        dnf -y -q builddep "/work/fedora/$p.spec"
        rpmbuild -bb --define "_sourcedir /work" --define "_topdir /build" "/work/fedora/$p.spec"
    done
    find /build/RPMS -name '*.rpm' ! -name '*-debug*' \
        -exec install -o "${OWNER%:*}" -g "${OWNER#*:}" -m 644 {} /out/ \; ;;
*)  echo "unknown distribution $distro" >&2; exit 64 ;;
esac
