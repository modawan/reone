#!/usr/bin/env bash
# Package a reone build as an AppImage, a tarball and corresponding source.
#
# usage: make-packages.sh BUILD_DIR VERSION LIB_DIRS OUT_DIR
#
#   BUILD_DIR  a CMake build of this checkout's HEAD with CMAKE_INSTALL_PREFIX=/usr
#   VERSION    goes into the file names, e.g. 0.23.0 or 0.23.0-rc1-12-gabc1234
#   LIB_DIRS   vcpkg's installed/<triplet>/lib and wxWidgets' lib, in that
#              order, separated by a colon. Keep the vcpkg downloads and
#              use build-wxwidgets.sh so the source archives are available.
#   OUT_DIR    receives reone-VERSION-x86_64.AppImage,
#              reone-VERSION-linux-x86_64.tar.gz,
#              reone-VERSION-linux-source.tar.xz and
#              reone-VERSION-linux-x86_64.sha256
#
# What is bundled, deterministically: every shared library the applications
# load that resolves into LIB_DIRS, i.e. everything the build compiled itself.
# Everything else comes from the system it runs on: glibc, libstdc++, the
# OpenGL driver, X11 and Wayland (which SDL loads at run time), ALSA (which
# OpenAL Soft loads at run time) and GTK for the launcher and the toolkit.
# Bundling any of those breaks on systems whose drivers or plugins expect
# their own copy. The script fails if a bundled binary would still load
# anything from LIB_DIRS, and prints what it expects from the system.
#
# Needs: git, cmake, patchelf, strip, objdump, ldd, curl, coreutils, GNU tar,
# xz. Downloads appimagetool, the AppImage runtime and sources by checksum.
set -euo pipefail

if [ $# -ne 4 ]; then
    sed -n '2,14p' "$0" >&2
    exit 2
fi
build_dir=$(readlink -f "$1")
version=$2
lib_dirs=()
IFS=: read -r -a given_lib_dirs <<<"$3"
for d in "${given_lib_dirs[@]}"; do
    lib_dirs+=("$(readlink -f "$d")")
done
if [ "${#lib_dirs[@]}" -ne 2 ]; then
    echo "Expected VCPKG_PREFIX/lib:WX_PREFIX/lib" >&2
    exit 2
fi
vcpkg_prefix=${lib_dirs[0]%/lib}
triplet=${vcpkg_prefix##*/}
vcpkg=${vcpkg_prefix%/installed/*}
wx_prefix=${lib_dirs[1]%/lib}
lib_path=$(IFS=:; echo "${lib_dirs[*]}")
out_dir=$(readlink -m "$4")
here=$(dirname "$(readlink -f "$0")")

appimagetool_url=https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
appimagetool_sha256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
runtime_sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
appdir=$work/AppDir
licenses=$appdir/usr/share/licenses/reone
source_name=reone-$version-linux-source
source_dir=$work/$source_name

# Whether a path lies in one of LIB_DIRS.
in_lib_dirs() {
    local d
    for d in "${lib_dirs[@]}"; do
        case "$1" in "$d"/*) return 0 ;; esac
    done
    return 1
}

is_elf() {
    [ -f "$1" ] && [ ! -L "$1" ] && [ "$(head -c 4 "$1")" = $'\x7fELF' ]
}

echo "== install"
DESTDIR=$appdir cmake --install "$build_dir" --prefix /usr

echo "== bundle libraries from $lib_path"
mkdir -p "$appdir/usr/lib/reone"
apps=()
for f in "$appdir"/usr/bin/* "$appdir"/usr/libexec/reone/*; do
    if is_elf "$f"; then
        apps+=("$f")
    fi
done
# ldd lists the whole dependency closure, so one pass over the applications
# finds every library to bundle. Each is copied under the name it is linked
# by (its soname), with symlinks resolved.
for f in "${apps[@]}"; do
    LD_LIBRARY_PATH=$lib_path ldd "$f" | awk '$2 == "=>" && $3 ~ /^\// { print $1, $3 }'
done | sort -u | while read -r soname path; do
    if in_lib_dirs "$(readlink -f "$path")"; then
        cp -L "$path" "$appdir/usr/lib/reone/$soname"
    fi
done
chmod 755 "$appdir"/usr/lib/reone/*

echo "== strip and set RUNPATH"
for f in "${apps[@]}" "$appdir"/usr/lib/reone/*; do
    strip --strip-unneeded "$f"
done
for f in "${apps[@]}"; do
    case "$f" in
        "$appdir"/usr/libexec/reone/*) patchelf --set-rpath "\$ORIGIN/../../lib/reone" "$f" ;;
        *) patchelf --set-rpath "\$ORIGIN/../lib/reone" "$f" ;;
    esac
done
for f in "$appdir"/usr/lib/reone/*; do
    patchelf --set-rpath "\$ORIGIN" "$f"
done

echo "== check"
status=0
for f in "${apps[@]}" "$appdir"/usr/lib/reone/*; do
    deps=$(env -u LD_LIBRARY_PATH ldd "$f")
    if grep -q "not found" <<<"$deps"; then
        echo "${f#"$appdir"/}: missing libraries:"
        grep "not found" <<<"$deps"
        status=1
    fi
    while read -r soname path; do
        if in_lib_dirs "$(readlink -f "$path")"; then
            echo "${f#"$appdir"/}: still loads $soname from $path"
            status=1
        fi
    done < <(awk '$2 == "=>" && $3 ~ /^\// { print $1, $3 }' <<<"$deps")
done
# What a packaged binary links directly must be bundled or be something
# every desktop has: glibc, libstdc++, the OpenGL driver's libGL and libEGL,
# X11, Wayland and the GTK 3 stack. Anything else (libOpenGL.so.0 and
# libGLU.so.1, which Debian and Ubuntu do not install with Mesa; libSM and
# libICE) would fail to start on some of them.
system_libs='^(libc|libm|libdl|libpthread|librt|libutil|ld-linux-x86-64|libstdc\+\+|libgcc_s)\.so'
system_libs+='|^lib(GL|EGL|GLX)\.so|^libX[A-Za-z0-9]*\.so|^libxcb|^libxkbcommon|^libwayland-'
system_libs+='|^lib(gtk|gdk)-3\.so|^lib(glib|gobject|gio|gmodule|gthread)-2\.0\.so|^libgdk_pixbuf-2\.0\.so'
system_libs+='|^libpango|^libcairo|^libatk|^libharfbuzz|^libfontconfig|^libfreetype|^libz\.so'
for f in "${apps[@]}" "$appdir"/usr/lib/reone/*; do
    for needed in $(objdump -p "$f" | awk '$1 == "NEEDED" { print $2 }'); do
        [ -e "$appdir/usr/lib/reone/$needed" ] && continue
        if ! grep -qE "$system_libs" <<<"$needed"; then
            echo "${f#"$appdir"/} needs $needed, which is neither bundled nor on every desktop"
            status=1
        fi
    done
done
[ "$status" = 0 ] || exit 1
echo "bundled: $(cd "$appdir/usr/lib/reone" && printf '%s ' *)"
echo "from the system:"
for f in "${apps[@]}" "$appdir"/usr/lib/reone/*; do
    env -u LD_LIBRARY_PATH ldd "$f" | awk -v appdir="$appdir/" '$2 == "=>" && index($3, appdir) != 1 { print "  " $1 }'
done | sort -u

echo "== AppDir"
install -m755 "$here/AppRun" "$appdir/AppRun"
cp "$appdir/usr/share/applications/io.github.modawan.reone.desktop" "$appdir/"
cp "$appdir/usr/share/icons/hicolor/256x256/apps/io.github.modawan.reone.png" "$appdir/"
ln -s io.github.modawan.reone.png "$appdir/.DirIcon"
"$appdir/AppRun" --version

echo "== tools"
fetch() {
    curl -fsSL --retry 3 -o "$work/$2" "$1"
    echo "$3  $work/$2" | sha256sum -c -
}
fetch "$appimagetool_url" appimagetool "$appimagetool_sha256"
fetch "$runtime_url" runtime "$runtime_sha256"
chmod +x "$work/appimagetool"

echo "== licenses and corresponding source"
mkdir -p "$source_dir/downloads" "$licenses/AppImage"
git -C "$here/../.." archive --prefix=reone/ HEAD > "$source_dir/reone.tar"
git -C "$vcpkg" archive --prefix=vcpkg/ HEAD > "$source_dir/vcpkg.tar"
cp -a "$wx_prefix/share/licenses/wxWidgets" "$licenses/"
ln -s "$wx_prefix"/share/sources/wxWidgets-*.tar.bz2 "$source_dir/"

# vcpkg downloads both source and binary tools. Take the files whose
# SHA512s the installed ports' recipes pin, alongside the recipes and
# patches in vcpkg.tar. Include header-only ports' notices as well.
declare -A downloads
for file in "$vcpkg"/downloads/*; do
    [ -f "$file" ] || continue
    sum=$(sha512sum "$file")
    downloads[${sum%% *}]=$file
done
for list in "$vcpkg"/installed/vcpkg/info/*_"$triplet".list; do
    port=${list##*/}
    port=${port%%_*}
    copyright=$vcpkg_prefix/share/$port/copyright
    if [ -s "$copyright" ]; then
        install -Dm644 "$copyright" "$licenses/vcpkg/$port/copyright"
    fi
    found=false
    while read -r hash; do
        archive=${downloads[${hash,,}]:-}
        [ -n "$archive" ] || continue
        ln -sf "$archive" "$source_dir/downloads/"
        found=true
    done < <(grep -Eo '[[:xdigit:]]{128}' "$vcpkg/ports/$port/portfile.cmake")
    if grep -q "^$triplet/lib/.*\.so" "$list" && { ! "$found" || [ ! -s "$copyright" ]; }; then
        echo "Missing source or copyright for shared library port $port" >&2
        exit 1
    fi
done
for notice in COPYING cmudict.txt wxWidgets/docs/{licence,lgpl}.txt vcpkg/{libmad,ffmpeg,openal-soft}/copyright; do
    [ -s "$licenses/$notice" ] || { echo "Missing notice: $notice" >&2; exit 1; }
done

# glad's generated OpenGL definitions are Apache-2.0 licensed.
fetch https://www.apache.org/licenses/LICENSE-2.0.txt Apache-2.0.txt \
    cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30
mv "$work/Apache-2.0.txt" "$licenses/"

# The AppImage runtime statically links a patched libfuse and squashfuse.
# Match the runtime tag's scripts/common/install-dependencies.sh, including
# the patch and build scripts in the runtime source.
runtime_commit=dd6cebedcbddde9c82f89b011e8e1d40b6e43868
fetch "https://codeload.github.com/AppImage/type2-runtime/tar.gz/$runtime_commit" "$source_name/type2-runtime.tar.gz" \
    f5fec23be76e50e2445ed2d018bac49b367490fc483c62c4637e99ec705d27ba
fetch https://github.com/libfuse/libfuse/releases/download/fuse-3.15.0/fuse-3.15.0.tar.xz "$source_name/fuse-3.15.0.tar.xz" \
    70589cfd5e1cff7ccd6ac91c86c01be340b227285c5e200baa284e401eea2ca0
fetch https://github.com/vasi/squashfuse/archive/0.5.2.tar.gz "$source_name/squashfuse-0.5.2.tar.gz" \
    db0238c5981dabbd80ee09ae15387f390091668ca060a7bc38047912491443d3
tar -xOf "$source_dir/type2-runtime.tar.gz" "type2-runtime-$runtime_commit/LICENSE" > "$licenses/AppImage/LICENSE"
tar -xOf "$source_dir/fuse-3.15.0.tar.xz" fuse-3.15.0/{LICENSE,LGPL2.txt} > "$licenses/AppImage/libfuse.txt"
tar -xOf "$source_dir/squashfuse-0.5.2.tar.gz" squashfuse-0.5.2/LICENSE > "$licenses/AppImage/squashfuse.txt"
cat > "$licenses/SOURCE.txt" <<EOF
The matching source is available alongside these binaries in $source_name.tar.xz.
Extract reone.tar and vcpkg.tar, then put downloads/ in vcpkg/ for the port
sources. The release workflow in reone/.github/workflows/ and the scripts in
reone/packaging/linux/ contain the build options and packaging commands.
AppImage/ notices apply to the AppImage runtime only.
EOF

mkdir -p "$out_dir"
appimage=reone-$version-x86_64.AppImage
tarball=reone-$version-linux-x86_64.tar.gz

echo "== $appimage"
# --appimage-extract-and-run: CI runners and containers have no FUSE.
ARCH=x86_64 VERSION=$version "$work/appimagetool" --appimage-extract-and-run \
    --no-appstream --runtime-file "$work/runtime" "$appdir" "$out_dir/$appimage"

echo "== $tarball"
top=reone-$version-linux-x86_64
cp -a "$appdir" "$work/$top"
ln -s AppRun "$work/$top/reone"
tar -C "$work" --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@${SOURCE_DATE_EPOCH:-0}" -czf "$out_dir/$tarball" "$top"

# Dereference only the staging links to the cached upstream archives.
XZ_OPT=-1 tar -C "$work" --dereference --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@${SOURCE_DATE_EPOCH:-0}" -cJf "$out_dir/$source_name.tar.xz" "$source_name"

(cd "$out_dir" && sha256sum "$appimage" "$tarball" "$source_name.tar.xz" >"reone-$version-linux-x86_64.sha256")
cat "$out_dir/reone-$version-linux-x86_64.sha256"
