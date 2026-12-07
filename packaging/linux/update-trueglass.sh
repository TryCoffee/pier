#!/bin/bash
# Keeps the latest release's True Glass packages current:
#   [TAG=v0.1.0] packaging/linux/update-trueglass.sh arch fedora:44 fedora:45
# KWin only loads an effect built for its exact version. For every distribution whose KWin has no
# pier-dock-trueglass package in the release yet, builds one from the release's own source, tests it
# and attaches it. Older ones stay, for people who have not updated. Needs docker and gh (logged in).
set -euo pipefail
cd "$(dirname "$0")/../.."
repo=${GITHUB_REPOSITORY:-TryCoffee/pier}
tag=${TAG:-$(gh release view --repo "$repo" --json tagName --jq .tagName)}
assets=$(gh release view "$tag" --repo "$repo" --json assets --jq '.assets[].name')
work=$(mktemp -d)
trap 'git worktree remove --force "$work/src" 2>/dev/null || true; rm -rf "$work"' EXIT
added=0
for distro in "$@"; do
    case $distro in
    arch)     rel=x86_64.pkg.tar.zst
              kwin=$(docker run --rm --pull always --network host archlinux:latest sh -c 'pacman -Sy >/dev/null && pacman -Sp --print-format %v kwin' </dev/null | tail -1 | sed 's/-[^-]*$//') ;;
    fedora:*) rel=fc${distro#*:}.x86_64.rpm
              kwin=$(docker run --rm --pull always --network host "$distro" dnf -q repoquery --latest-limit=1 --qf '%{version}\n' kwin </dev/null | tail -1) ;;
    esac
    [[ $kwin =~ ^[0-9]+(\.[0-9]+)+$ ]] || { echo "$distro: could not read its KWin version ('$kwin')" >&2; exit 1; }
    if grep -qE "^pier-dock-trueglass-.*\.kwin${kwin//./\\.}-.*${rel//./\\.}\$" <<<"$assets"; then
        echo "$distro: KWin $kwin, package is there"
        continue
    fi
    echo "$distro: KWin $kwin is new, building True Glass from $tag"
    [ -d "$work/src" ] || git worktree add --quiet --detach "$work/src" "$tag"
    out=$work/${distro/:/}
    mkdir -p "$out/released"
    "$work/src/packaging/linux/build.sh" "$distro" "$out" pier-dock-trueglass
    gh release download "$tag" --repo "$repo" --dir "$out/released" --pattern "pier-dock-[0-9]*$rel"
    "$work/src/packaging/linux/smoke-test.sh" "$distro" "$out" "$work/smoke"
    gh release upload "$tag" --repo "$repo" "$out"/pier-dock-trueglass-*"$rel"
    added=1
done
if [ $added = 1 ]; then
    mkdir "$work/all" && gh release download "$tag" --repo "$repo" --dir "$work/all" --pattern 'pier-dock*'
    (cd "$work/all" && sha256sum pier-dock* > SHA256SUMS)
    gh release upload "$tag" --repo "$repo" --clobber "$work/all/SHA256SUMS"
fi
