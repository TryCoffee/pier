#!/bin/sh
# Builds Pier's packages in a container of the distribution, from this tree:
#   packaging/linux/build.sh arch|fedora:44|fedora:45 [OUTDIR] [pier-dock] [pier-dock-trueglass]
# OUTDIR (default dist/) gets the packages (both by default). The container starts fresh and fully
# updated every time: the True Glass effect must be built against the KWin users have today.
# The package manager installs exactly the build dependencies the packages declare. Needs docker.
set -eu
distro=${1:-}
case $distro in arch) image=archlinux:base-devel ;; fedora:[0-9]*) image=$distro ;;
    *) echo "usage: $0 arch|fedora:VERSION [outdir] [package...]" >&2; exit 64 ;; esac
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(mkdir -p "${2:-$root/dist}" && cd "${2:-$root/dist}" && pwd)
[ $# -ge 2 ] && shift 2 || shift
[ $# -gt 0 ] || set -- pier-dock pier-dock-trueglass
version=$(sed -n 's/^project(pier VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$version" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# the tracked files and the new ones that are not ignored, named like GitHub's archive of the tag
(cd "$root" && git ls-files -co --exclude-standard -z | xargs -0 ls -d 2>/dev/null | grep -v '^dist/' \
   | tar -T - --transform "s,^,pier-$version/," --sort=name --owner=0 --group=0 -czf "$work/pier-$version.tar.gz")
cp -r "$root/packaging/arch" "$root/packaging/fedora" "$root/packaging/linux/build-in-container.sh" "$work/"

# --network host: works without the bridge's veth module too
docker run --rm --pull always --network host -v "$work:/work:ro" -v "$out:/out" -e OWNER="$(id -u):$(id -g)" \
    "$image" sh /work/build-in-container.sh "${distro%%:*}" "$version" "$@" </dev/null
ls -l "$out"
