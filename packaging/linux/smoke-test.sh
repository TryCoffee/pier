#!/bin/sh
# Installs the built packages on a fresh distribution container and runs the dock in it:
#   packaging/linux/smoke-test.sh arch|fedora:44|fedora:45 PKGDIR [OUTDIR]
# PKGDIR needs pier-dock and/or pier-dock-trueglass for that distribution; a missing dock package is
# taken from PKGDIR/released if it is there. OUTDIR (default PKGDIR) gets screenshots and logs.
# A new user without any config, in a virtual KWin with its normal permission checks; see
# smoke-in-container.sh for the list of checks. Works without a GPU, but then KWin runs no effects, so
# of True Glass only the KWin version is checked. With an NVIDIA card and its container toolkit: SMOKE_DOCKER_ARGS='--device nvidia.com/gpu=all'.
set -eu
distro=${1:-}; pkgdir=${2:-}
case $distro in arch) image=archlinux:latest ;; fedora:[0-9]*) image=$distro ;; *) image= ;; esac
[ -n "$image" ] && [ -d "$pkgdir" ] || { echo "usage: $0 arch|fedora:VERSION PKGDIR [outdir]" >&2; exit 64; }
here=$(cd "$(dirname "$0")" && pwd)
pkgdir=$(cd "$pkgdir" && pwd)
out=$(mkdir -p "${3:-$pkgdir}" && cd "${3:-$pkgdir}" && pwd)
# SYS_NICE: kwin_wayland carries that file capability and does not start without it
# shellcheck disable=SC2086
docker run --rm --network host --cap-add SYS_NICE ${SMOKE_DOCKER_ARGS:-} -e OWNER="$(id -u):$(id -g)" \
    -v "$pkgdir:/pkg:ro" -v "$here:/t:ro" -v "$out:/out" "$image" bash /t/smoke-in-container.sh </dev/null
