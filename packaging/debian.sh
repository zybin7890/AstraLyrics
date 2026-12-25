#!/usr/bin/env bash
# Build and validate a Debian 13 amd64 package without installing it.
# Run bash packaging/debian.sh [output-dir] from the source checkout.
# BUILD_DIR can be an existing, isolated AstraLyrics CMake tree.
set -euo pipefail
umask 022

src=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
output=${1:-"$src/dist"}
name=astralyrics
arch=$(dpkg --print-architecture)
[[ $arch == amd64 ]] || { echo "AstraLyrics targets amd64." >&2; exit 1; }
for tool in cmake ninja ctest dpkg-shlibdeps dpkg-deb desktop-file-validate strip xvfb-run dbus-run-session python3; do
    command -v "$tool" >/dev/null || { echo "Required command missing: $tool" >&2; exit 1; }
done
mkdir -p -- "$output"
output=$(realpath -- "$output")
base=$(realpath -e -- "${TMPDIR:-/tmp}")
staging=$(mktemp -d "$base/astralyrics-package-XXXXXXXX")
cleanup() {
    if [[ $staging == "$base"/astralyrics-package-???????? && -d $staging && -O $staging &&
          ! -L $staging && $(realpath -e -- "$staging") == "$staging" ]]; then
        rm -rf -- "$staging"
    fi
}
trap cleanup EXIT
export HOME="$staging/home" TMPDIR="$staging/tmp" XDG_RUNTIME_DIR="$staging/runtime"
export XDG_CACHE_HOME="$staging/cache" XDG_CONFIG_HOME="$staging/config" XDG_DATA_HOME="$staging/data"
export LC_ALL=C.UTF-8
mkdir -m 700 -- "$HOME" "$TMPDIR" "$XDG_RUNTIME_DIR" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(stat -c %Y "$src/CMakeLists.txt")}
build=${BUILD_DIR:-"$staging/build"}
mkdir -p -- "$build"
build=$(realpath -- "$build")
pkg-config --exists libsecret-1
cmake -S "$src" -B "$build" -G Ninja -DASTRA_APPS=lyrics -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
nice -n 10 cmake --build "$build" --parallel "${JOBS:-2}"
xvfb-run -a ctest --test-dir "$build" --no-tests=error --output-on-failure
python3 "$src/media/tests/mpris_fixture.py" "$build/media/test_media"
export QT_QPA_PLATFORM=offscreen
cd "$staging"
pkg="$staging/package"
doc="$pkg/usr/share/doc/$name"
exe="$pkg/usr/bin/$name"
install -Dm755 "$build/lyrics/AstraLyrics" "$exe"
strip --strip-unneeded "$exe"
install -Dm644 "$src/packaging/$name.desktop" "$pkg/usr/share/applications/$name.desktop"
desktop-file-validate "$pkg/usr/share/applications/$name.desktop"
install -Dm644 "$src/art/lyrics.png" "$pkg/usr/share/icons/hicolor/256x256/apps/$name.png"
if [[ -f "$src/art/lyrics.svg" ]]; then
    install -Dm644 "$src/art/lyrics.svg" "$pkg/usr/share/icons/hicolor/scalable/apps/$name.svg"
fi
mkdir -p "$doc" "$pkg/DEBIAN" debian
{
    cat "$src/LICENSE"
    printf '\n\nBundled Lucide icons\n'
    cat "$src/lyrics/art/Lucide.txt"
    printf '\n\nQt 6 and libsecret are provided by Debian packages.\n'
    printf '%s\n' 'See /usr/share/doc/libqt6widgets6/copyright and /usr/share/doc/libsecret-1-0/copyright.'
} > "$doc/copyright"
gzip -9n < "$src/lyrics/README.md" > "$doc/README.md.gz"
if [[ -f "$src/THIRD_PARTY.md" ]]; then
    gzip -9n < "$src/THIRD_PARTY.md" > "$doc/THIRD_PARTY.md.gz"
fi
cat > debian/control <<'EOF'
Source: astralyrics
Section: sound
Priority: optional
Maintainer: AstraLyrics contributors
Rules-Requires-Root: no

Package: astralyrics
Architecture: amd64
Depends: ${shlibs:Depends}, qt6-qpa-plugins, ca-certificates, dbus-session-bus
Description: Astra Lyrics synchronized lyrics viewer and Spotify controller
 Synchronize lyrics with MPRIS and Spotify Connect.
EOF
deps=$(dpkg-shlibdeps -O "$exe" | sed -n 's/^shlibs:Depends=//p')
[[ -n $deps ]] || { echo "Cannot resolve shared library dependencies." >&2; exit 1; }
size=$(du -sk "$pkg/usr" | cut -f1)
version=$("$exe" --version)
[[ $version == 'AstraLyrics '* ]] || { echo "Unexpected application version." >&2; exit 1; }
version=${version#AstraLyrics }
dpkg --validate-version "$version"
cat > "$pkg/DEBIAN/control" <<EOF
Package: $name
Version: $version
Section: sound
Priority: optional
Architecture: $arch
Maintainer: AstraLyrics contributors
Installed-Size: $size
Depends: $deps, qt6-qpa-plugins, ca-certificates, dbus-session-bus
Recommends: fonts-noto-cjk, qt6-translations-l10n, qt6-wayland, qt6-image-formats-plugins
Suggests: gnome-keyring
Description: Astra Lyrics synchronized lyrics viewer and Spotify controller
 View, edit, and export timed lyrics and follow the current media session.
 Optional Spotify controls work with an existing Spotify playback device.
EOF
(cd "$pkg" && find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
filename="${name}_${version}_${arch}.deb"
dpkg-deb --build --root-owner-group --threads-max=1 -Zxz -z6 "$pkg" "$staging/$filename"
dpkg-deb --info "$staging/$filename"
dpkg-deb --raw-extract "$staging/$filename" "$staging/test-root"
(cd "$staging/test-root" && md5sum --check DEBIAN/md5sums)
[[ $("$staging/test-root/usr/bin/$name" --version) == "AstraLyrics $version" ]]
install -m644 "$staging/$filename" "$output/$filename"
(cd "$output" && sha256sum "$filename" | tee "$filename.sha256")
