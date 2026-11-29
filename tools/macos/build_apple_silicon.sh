#!/bin/sh
# Local Apple silicon release from the patched OXCE tree and the selected dependencies.
# Each revision gets its own package, assembled from current source data and documentation.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION=$(sed -n 's/^version: *//p' "$ROOT/mod/OpenXcom3D/metadata.yml")
COMMIT=$(git -C "$ROOT" rev-parse HEAD)
BUILD_TAG="${OX3D_BUILD_TAG:-$(git -C "$ROOT" rev-parse --short HEAD)}"
case "$BUILD_TAG" in ''|*[!A-Za-z0-9._-]*) echo "invalid build tag: $BUILD_TAG" >&2; exit 1 ;; esac
TARGET="${OX3D_TARGET:-baseline}"
case "$TARGET" in
    baseline)
        B="$ROOT/OpenXcom/build-apple-silicon"
        PREFIX="$ROOT/OpenXcom/build-macos/deps/prefix"
        VARIANT=AppleSilicon
        CPU_FLAGS=""
        ;;
    apple-m4)
        B="$ROOT/OpenXcom/build-m4-optimized"
        PREFIX="$B/deps/prefix"
        VARIANT=M4
        CPU_FLAGS="-mcpu=apple-m4"
        ;;
    *) echo "unknown OX3D_TARGET: $TARGET" >&2; exit 1 ;;
esac
NAME="OpenXcom3D-$VERSION-macos-$VARIANT-$BUILD_TAG"
R="$ROOT/release/$NAME"
APP="$R/OpenXcom3D.app"
C="$APP/Contents"
JOBS="${JOBS:-8}"
[ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = arm64 ] || {
    echo "Build this release on an Apple silicon Mac." >&2; exit 1;
}
[ -f "$PREFIX/lib/libSDL2-2.0.0.dylib" ] || {
    echo "Build the libraries first with the matching OX3D_TARGET (tools/macos/build_libs.sh)." >&2; exit 1;
}
[ ! -e "$R" ] && [ ! -e "$R.zip" ] || {
    echo "Package already exists: $R; set a new OX3D_BUILD_TAG for another build." >&2; exit 1;
}

# Use the selected Apple silicon CPU target; apple-m4 also runs on M5 when
# the build host's compiler does not yet know apple-m5.
# Keep normal floating-point semantics; enable ThinLTO on the -O3 release.
FLAGS="$CPU_FLAGS -ffile-prefix-map=$ROOT/OpenXcom/="
PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" \
    cmake -S "$ROOT/OpenXcom" -B "$B" \
    -DCMAKE_BUILD_TYPE=Release -DDEV_BUILD=OFF -DOXCE_FIRSTPERSON=ON \
    -DBUILD_PACKAGE=OFF -DCREATE_BUNDLE=OFF -DPKG_CONFIG_ARGN=--static \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
    -DCMAKE_POLICY_DEFAULT_CMP0069=NEW \
    -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON \
    -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS"
cmake --build "$B" -j "$JOBS"

# Package current resources directly: an earlier release may have the same version number.
mkdir -p "$C/MacOS" "$C/Frameworks" "$C/Resources/data" "$C/Resources/mods" "$R/licenses"
mkdir -p "$R/docs"
cp "$ROOT/docs/CONTROLLERS.md" "$R/docs/"
cp "$ROOT/tools/macos/play.sh" "$C/MacOS/openxcom3d"
chmod 755 "$C/MacOS/openxcom3d"
cp -R "$ROOT/OpenXcom/bin/common" "$ROOT/OpenXcom/bin/standard" "$C/Resources/data/"
cp -R "$ROOT/OpenXcom/mod/OpenXcom3D" "$C/Resources/mods/"
cp "$ROOT/OpenXcom/res/mac/AppIcon.icns" "$C/Resources/AppIcon.icns"
cp "$ROOT/tools/macos/README-macOS.txt" "$ROOT/README.md" "$ROOT/OpenXcom3D_manual.md" \
    "$ROOT/openxcom3d.patch" "$ROOT/docs/logo/openxcom3d_logo.png" "$R/"
cp "$ROOT/OpenXcom/LICENSE.txt" "$R/LICENSE.txt"
for part in SDL2/LICENSE.txt sdl12-compat/LICENSE.txt SDL_image/COPYING SDL_mixer/COPYING SDL_mixer/timidity/COPYING \
    SDL_gfx/COPYING libpng/LICENSE libogg/COPYING libvorbis/COPYING; do
    cp "$PREFIX/../work/$part" "$R/licenses/$(echo "$part" | tr '/' '-')"
done
# Keep the launcher defaults and bundle metadata in step with the upstream macOS packager.
python3 - "$ROOT" "$C" "$VERSION" "$VARIANT" "$COMMIT" "$TARGET" "$BUILD_TAG" <<'PY'
import hashlib, json, plistlib, re, subprocess, sys
from pathlib import Path
root, contents = map(Path, sys.argv[1:3])
version, variant, commit, target, build_tag = sys.argv[3:]
packager = (root / 'tools/make_release_macos.sh').read_text()
options = re.search(r'cat > "\$C/Resources/options\.cfg" <<\x27CFG\x27\n(.*?)\nCFG', packager, re.S)
plist = re.search(r'cat > "\$C/Info\.plist" <<PLIST\n(.*?)\nPLIST', packager, re.S)
if options is None or plist is None:
    raise SystemExit('Upstream macOS package templates changed; update this packager.')
(contents / 'Resources/options.cfg').write_text(options.group(1) + '\n')
metadata = plistlib.loads(plist.group(1).replace('$VERSION', version).encode())
metadata.update(CFBundleDisplayName=f'OpenXcom3D {variant}',
                CFBundleName=f'OpenXcom3D {variant}',
                CFBundleIdentifier=f'io.github.b0realis.openxcom3d.{variant}',
                OpenXcom3DSourceRevision=commit, OpenXcom3DBuildTarget=target)
(contents / 'Info.plist').write_bytes(plistlib.dumps(metadata))
info = {'source_commit': commit, 'version': version, 'target': target,
        'build_tag': build_tag,
        'source_patch_sha256': hashlib.sha256((root / 'openxcom3d.patch').read_bytes()).hexdigest(),
        'architecture': 'arm64', 'optimization': ['-O3', '-flto=thin'],
        'png_arm_neon': target == 'apple-m4'}
if target == 'apple-m4':
    info['optimization'].append('-mcpu=apple-m4')
source_changes = subprocess.check_output(['git', '-C', str(root), 'diff', '--binary', 'HEAD', '--',
                                         'openxcom3d.patch', 'src/FirstPerson', 'mod/OpenXcom3D'])
if source_changes:
    changes_name = 'LOCAL-SOURCE-CHANGES.patch'
    (contents.parent.parent / changes_name).write_bytes(source_changes)
    info['local_source_changes'] = changes_name
    info['local_source_changes_sha256'] = hashlib.sha256(source_changes).hexdigest()
(contents.parent.parent / 'BUILD-INFO.json').write_text(json.dumps(info, indent=2) + '\n')
PY
cp "$B/bin/openxcom" "$C/MacOS/openxcom"
strip -x "$C/MacOS/openxcom"
for path in $(otool -l "$C/MacOS/openxcom" | awk '$1 == "cmd" && $2 == "LC_RPATH" { getline; getline; print $2 }' | sort -u); do
    install_name_tool -delete_rpath "$path" "$C/MacOS/openxcom"
done
install_name_tool -add_rpath @executable_path/../Frameworks "$C/MacOS/openxcom"
for name in libSDL-1.2.0.dylib libSDL2-2.0.0.dylib; do
    lib="$C/Frameworks/$name"
    cp "$PREFIX/lib/$name" "$lib"
    if [ "$(lipo -archs "$lib")" != arm64 ]; then
        lipo "$lib" -thin arm64 -output "$lib.arm64"
        mv "$lib.arm64" "$lib"
    fi
done
codesign --force --sign - "$C"/Frameworks/*.dylib
codesign --force --sign - "$C/MacOS/openxcom"
codesign --force --sign - "$APP"

for binary in "$C/MacOS/openxcom" "$C"/Frameworks/*.dylib; do
    [ "$(lipo -archs "$binary")" = arm64 ] || { echo "Not arm64-only: $binary" >&2; exit 1; }
    otool -L "$binary" | tail -n +2 | awk '{ print $1 }' | while read -r dep; do
        case "$dep" in
            /usr/lib/*|/System/Library/*) ;;
            @rpath/libSDL-1.2.0.dylib|@rpath/libSDL2-2.0.0.dylib)
                [ -f "$C/Frameworks/${dep#@rpath/}" ] ;;
            *) echo "Unbundled dependency: $dep" >&2; exit 1 ;;
        esac
    done
done
codesign --verify --deep --strict "$APP"
plutil -lint "$C/Info.plist"
arch -arm64 "$C/MacOS/openxcom" -version
if [ "$TARGET" = apple-m4 ]; then
cat > "$R/README-M4.txt" <<'TXT'
OpenXcom3D: Apple M4 release

Game: arm64 only, -O3, -mcpu=apple-m4, ThinLTO, release symbols stripped.
All eight bundled third-party libraries are rebuilt from the upstream pinned
sources with -O3, -mcpu=apple-m4 and ThinLTO. PNG uses ARM NEON optimizations.
Game source provenance is in BUILD-INFO.json. Any local source changes are
included as a patch. Original assets and floating-point settings are unchanged.

Use this CPU-specific build on an M4 or M5 Mac. The baseline AppleSilicon and
universal releases remain available for comparison and other Mac models.
All builds use the same saves and options, in:
  ~/Library/Application Support/OpenXcom3D
Run only one build at a time when comparing them.

Original UFO or TFTD game data is required (see README-macOS.txt).
No gameplay performance gain has been measured yet. Profile-guided tuning
requires representative gameplay data, which is not installed on the build host.

Rebuild from the repository root:
  OX3D_TARGET=apple-m4 sh tools/macos/build_libs.sh
  OX3D_TARGET=apple-m4 sh tools/macos/build_apple_silicon.sh
TXT
else
cat > "$R/README-AppleSilicon.txt" <<'TXT'
OpenXcom3D: local Apple silicon release (including M5)

Built from the same game source as the standard macOS release, with:
  arm64 only; -O3; ThinLTO; release symbols stripped.
  The two bundled SDL libraries retain the upstream build settings and are
  reduced to their arm64 slices. Floating-point behavior is unchanged.

This uses the compiler's baseline Apple silicon CPU target. The installed
Apple Clang 17 does not recognize -mcpu=apple-m5, so no M5-specific tuning is
claimed. Use the standard universal macOS build for an Intel Mac.
It uses the same saves and options as the standard build, in:
  ~/Library/Application Support/OpenXcom3D
Run only one build at a time when comparing them.

Original UFO or TFTD game data is required (see README-macOS.txt).
No gameplay performance gain has been measured yet.
Rebuild with: sh tools/macos/build_apple_silicon.sh
TXT
fi
sh "$ROOT/tools/macos/package_launchers.sh" "$R"
(cd "$ROOT/release" && ditto -c -k --keepParent "$NAME" "$NAME.zip")
unzip -tq "$ROOT/release/$NAME.zip"
echo "Apple silicon release: $APP"
echo "Archive: $ROOT/release/$NAME.zip"
