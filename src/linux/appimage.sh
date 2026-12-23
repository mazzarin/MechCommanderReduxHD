#!/bin/sh
# Packs a built MCRedux into an AppImage: one file that runs on any distribution with the glibc it was built against.
#
#   src/linux/appimage.sh <MCRedux> <output.AppImage> [work folder]
#
# The menus' files come with the program, in the "ui" folder beside it (the build puts them there).
#
# The work folder (by default "appimage" beside MCRedux) gets the AppDir and the pinned tools, appimagetool and the
# runtime that starts the AppImage, which are downloaded once and checked. Nothing is installed. MCRedux must have the
# C++ runtime linked in, as the release build does (-static-libgcc -static-libstdc++ -Wl,--as-needed): no libraries are
# packed, so it may need only glibc's. SDL loads the desktop's own libraries when the game runs.
set -eu

TOOL_URL=https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
TOOL_SHA256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
RUNTIME_URL=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

if [ $# -lt 2 ] || [ $# -gt 3 ]; then
  echo "Usage: $0 <MCRedux> <output.AppImage> [work folder]" >&2
  exit 2
fi

source_dir=$(cd "$(dirname "$0")" && pwd)
program=$1
output=$2
work=${3:-$(dirname "$program")/appimage}

# fetch <url> <sha256> <file>: downloads the file, unless it is there already.
fetch() {
  if ! echo "$2  $3" | sha256sum --check --status 2>/dev/null; then
    curl --fail --silent --show-error --location --retry 3 --output "$3" "$1"
    echo "$2  $3" | sha256sum --check --quiet
  fi
}

needed=$(LC_ALL=C readelf --dynamic "$program" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')

for library in $needed; do
  case $library in
    libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | librt.so.1 | ld-linux-x86-64.so.2) ;;
    *)
      echo "$program needs $library, which not every system has: link it in (see the top of $0)." >&2
      exit 1
      ;;
  esac
done

ui=$(dirname "$program")/ui

if [ ! -d "$ui" ]; then
  echo "No menus' files in $ui: give the program in its build folder." >&2
  exit 1
fi

mkdir -p "$work" "$(dirname "$output")"
fetch "$TOOL_URL" "$TOOL_SHA256" "$work/appimagetool"
fetch "$RUNTIME_URL" "$RUNTIME_SHA256" "$work/runtime"
chmod +x "$work/appimagetool"

app_dir=$work/MCRedux.AppDir
rm -rf "$app_dir"
install -D -m 755 "$program" "$app_dir/usr/bin/MCRedux"
cp -R "$ui" "$app_dir/usr/bin/ui"
install -D -m 644 "$source_dir/MCRedux.desktop" "$app_dir/usr/share/applications/MCRedux.desktop"
install -D -m 644 "$source_dir/MCRedux.png" "$app_dir/usr/share/icons/hicolor/256x256/apps/MCRedux.png"
ln -s usr/bin/MCRedux "$app_dir/AppRun"
ln -s usr/share/applications/MCRedux.desktop "$app_dir/MCRedux.desktop"
ln -s usr/share/icons/hicolor/256x256/apps/MCRedux.png "$app_dir/MCRedux.png"
ln -s MCRedux.png "$app_dir/.DirIcon"

# appimagetool is an AppImage itself; unpacking it to run it needs no FUSE. --no-appstream: there's no metainfo file.
ARCH=x86_64 "$work/appimagetool" --appimage-extract-and-run --no-appstream --runtime-file "$work/runtime" \
  "$app_dir" "$output"
