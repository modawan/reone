#!/usr/bin/env bash
# usage: smoke-test.sh APPIMAGE TARBALL
# Exercise both entry points from an unrelated directory. Reaching the
# deliberately invalid game key proves the engine got past shader loading.
set -euo pipefail

appimage=$(readlink -f "$1")
tarball=$(readlink -f "$2")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"

cp "$appimage" reone.AppImage
chmod +x reone.AppImage
./reone.AppImage --appimage-extract >/dev/null
root=$tmp/squashfs-root
mkdir "user's apps"
tar xf "$tarball" -C "user's apps"
unpacked=("$tmp/user's apps"/*)
for tree in "$root" "${unpacked[@]}"; do
    for notice in COPYING cmudict.txt wxWidgets/docs/licence.txt vcpkg/libmad/copyright; do
        test -s "$tree/usr/share/licenses/reone/$notice" || { echo "missing $notice in $tree"; exit 1; }
    done
done

echo "== libraries"
status=0
checked=0
while IFS= read -r -d '' f; do
    [ "$(head -c 4 "$f")" = $'\x7fELF' ] || continue
    checked=$((checked + 1))
    if ! deps=$(ldd "$f" 2>&1) || grep -q 'not found' <<<"$deps"; then
        echo "${f#"$root"/}:"
        echo "$deps"
        status=1
    fi
done < <(find "$root/usr/bin" "$root/usr/libexec/reone" "$root/usr/lib/reone" -type f -print0)
[ "$checked" -gt 0 ] || { echo "no binaries found in the AppImage"; exit 1; }
[ "$status" = 0 ] || exit 1
echo "$checked binaries resolve all their libraries"

echo "== version"
version=$(./reone.AppImage --appimage-extract-and-run --version)
echo "$version"
case "$version" in
    "reone "?*) ;;
    *) echo "unexpected --version output"; exit 1 ;;
esac

echo "== engine"
unset XDG_CONFIG_HOME XDG_STATE_HOME XDG_DATA_HOME
export SDL_VIDEO_DRIVER=offscreen
# OpenAL's null backend: a container has no sound device, and minimal ones
# (Fedora's) not even ALSA, which every desktop has and OpenAL loads at run
# time. Without a device the engine stops before it gets to the shader pack.
export ALSOFT_DRIVERS=null
mkdir elsewhere
mkdir -p stub-game/streamwaves
printf 'NOT A KEY FILE' >stub-game/chitin.key
cd elsewhere
for entry in "$root/AppRun" "${unpacked[0]}/reone"; do
    HOME=$(mktemp -d "$tmp/home.XXXXXX")
    export HOME
    [[ $("$entry" --version) == "$version" ]]
    if "$entry" --game "$tmp/stub-game" --headless 1; then
        echo "$entry accepted a stub game directory"
        exit 1
    fi
    log=$HOME/.local/state/reone/engine.log
    cat "$log"
    [ -z "$(ls -A)" ] || { echo "$entry wrote to the current directory:"; ls -A; exit 1; }
    grep -q 'Engine failure' "$log"
    grep -q 'KEY signature' "$log"
done
echo "smoke test passed"
