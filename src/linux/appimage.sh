#!/bin/sh
# Port-only (the personal build): packs a Linux build as players get it, one AppImage that needs nothing installed: the
# game, the map editor's program and the menus' files, with the licences of the code in them.
#
#   src/linux/appimage.sh <build folder> <output.AppImage> [work folder]
#
# The work folder ("appimage" in the build's by default) gets the packing tool and the starter that opens an AppImage,
# downloaded once from their project's release pages and checked against the SHA-256 here; the licences file; and what
# is packed. The programs packed are stripped of their names: the build folder's are the ones a crash is read with.
#
# The AppImage names no address for updates, so other tools leave it alone: the game updates it (MCAppImage.h).
#
# Needs binutils, curl, Python 3 and PowerShell (pwsh), which makes the licences file as Windows' setup's is made.
#
# From Lukas-tek-no-logic's Linux build, pull request 7: the tools and their hashes, the libraries' check, the layout.
set -eu

TOOL_URL=https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
TOOL_SHA256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
# Its notices are in appimage-starter.txt, which goes with the version here. One that clears away what it unpacks (its
# issue 166) would do so after the game has (MCAppImage::MCUnpackedCopy), and end with an error for it.
STARTER_URL=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
STARTER_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# The oldest C library it's to start with, by which INSTALL-Linux.txt names the systems.
GLIBC=2.38

if [ $# -lt 2 ] || [ $# -gt 3 ]; then
  echo "Usage: $0 <build folder> <output.AppImage> [work folder]" >&2
  exit 2
fi

fail() {
  echo "appimage.sh: $1" >&2
  exit 1
}

here=$(cd "$(dirname "$0")" && pwd)
source=$(cd "$here/.." && pwd)
build=$(cd "$1" && pwd)
# Run by its path below, never looked for as a command.
case $2 in
  */*) output=$2 ;;
  *) output=./$2 ;;
esac
work=${3:-$build/appimage}

# fetch <address> <SHA-256> <file>: downloads the file, unless it's there already, and stops at one that isn't it.
fetch() {
  if ! echo "$2  $3" | sha256sum --check --status 2>/dev/null; then
    curl --fail --silent --show-error --location --proto =https --retry 3 --output "$3" "$1"
    echo "$2  $3" | sha256sum --check --quiet || fail "$1 isn't the file it was"
  fi
}

mkdir -p "$work" "$(dirname "$output")"
work=$(cd "$work" && pwd)
fetch "$TOOL_URL" "$TOOL_SHA256" "$work/appimagetool"
fetch "$STARTER_URL" "$STARTER_SHA256" "$work/starter"
chmod +x "$work/appimagetool"

packed=$work/MCRedux.AppDir
rm -rf "$packed"
mkdir -p "$packed/usr/bin"

for name in MCRedux MCEditor; do
  program=$packed/usr/bin/$name
  strip --strip-all -o "$program" "$build/$name"
  chmod 755 "$program"

  # Asked by themselves, not in a pipe, which would hide a readelf that stopped partway.
  dynamic=$(LC_ALL=C readelf --dynamic "$program") || fail "what $name needs can't be read"
  versions=$(LC_ALL=C readelf --version-info "$program") || fail "the glibc $name needs can't be read"

  # No libraries are packed: the C++ library is linked in, and SDL loads the desktop's own when the game runs.
  needed=$(printf '%s\n' "$dynamic" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
  [ -n "$needed" ] || fail "what $name needs can't be read"

  for library in $needed; do
    case $library in
      libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | librt.so.1 | ld-linux-x86-64.so.2) ;;
      *) fail "$name needs $library, which not every system has: link it in" ;;
    esac
  done

  # Whoever built it isn't named in it (src/linux/CMakeLists.txt's path maps).
  if LC_ALL=C grep --quiet --fixed-strings "$(dirname "$source")/" "$program"; then
    fail "$name holds the path of the folder it was built in"
  fi

  glibc=$(printf '%s\n' "$versions" | sed -n 's/.*GLIBC_\([0-9][0-9.]*\).*/\1/p' | sort -V | tail -1)
  [ -n "$glibc" ] || fail "the glibc $name needs can't be read"
  echo "$name needs glibc $glibc or later"

  if [ "$(printf '%s\n' "$glibc" "$GLIBC" | sort -V | tail -1)" != "$GLIBC" ]; then
    fail "$name needs glibc $glibc: src/docs/INSTALL-Linux.txt promises that $GLIBC will do"
  fi
done

cp -R "$build/ui" "$packed/usr/bin/ui"
install -D -m 644 "$here/MCRedux.desktop" "$packed/usr/share/applications/MCRedux.desktop"

# The controls the game puts in Steam on a Steam Deck (MCSteamDeck.h).
layout=controller_neptune_mechcommander_redux_hd.vdf
install -D -m 644 "$here/$layout" "$packed/usr/share/MCRedux/$layout"

licences=$packed/usr/share/doc/MCRedux/licences.txt
pwsh -NoProfile -File "$source/installer/windows/make_licences.ps1" -LibDir "$source/lib" -Out "$licences" \
  -Platform linux -Also "$here/appimage-starter.txt"
[ -s "$licences" ] || fail "there's no licences file"
cp "$licences" "$work/licences.txt"

# The program's own icon: Windows' largest, a PNG of 256 pixels inside MCRedux.ico.
icon=$packed/usr/share/icons/hicolor/256x256/apps/MCRedux.png
mkdir -p "$(dirname "$icon")"
python3 -I - "$source/res/MCRedux.ico" "$icon" <<'EOF'
import struct
import sys

with open(sys.argv[1], "rb") as file:
    ico = file.read()

# The file's head (three words, the last the count of its pictures), then 16 bytes for each: its width and height (0 is
# 256), and at the end how many bytes it has and where.
for index in range(struct.unpack_from("<3H", ico)[2]):
    width, height, size, start = struct.unpack_from("<BB6xII", ico, 6 + 16 * index)
    picture = ico[start:start + size]

    if (width, height) == (0, 0) and picture.startswith(b"\x89PNG\r\n"):
        with open(sys.argv[2], "wb") as file:
            file.write(picture)

        break
else:
    sys.exit("appimage.sh: MCRedux.ico has no PNG of 256 pixels")
EOF

ln -s usr/bin/MCRedux "$packed/AppRun"
ln -s usr/share/applications/MCRedux.desktop "$packed/MCRedux.desktop"
ln -s usr/share/icons/hicolor/256x256/apps/MCRedux.png "$packed/MCRedux.png"
ln -s MCRedux.png "$packed/.DirIcon"

# The tool is an AppImage itself; unpacking it to run it needs no FUSE. --no-appstream: there's no metainfo file.
ARCH=x86_64 "$work/appimagetool" --appimage-extract-and-run --no-appstream --runtime-file "$work/starter" \
  "$packed" "$output"
chmod 755 "$output"
information=$("$output" --appimage-updateinformation) || fail "the AppImage doesn't say where its updates are"
[ -z "$information" ] || fail "the AppImage names an address for updates"
echo "$output: $(stat -c %s "$output") bytes, $(sha256sum "$output" | cut -d ' ' -f 1)"
