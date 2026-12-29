#!/bin/sh
# Port-only (Redux HD): makes the map editor's icons again, src/res/MCEditor.icns and src/apps/MCEditor/res/mainframe.ico.
#
#     sh src/mac/tools/editor_icon.sh <m0206-combined.png> <OPENING.mp4>
#
# Both pictures are of the HD art pack, which isn't in the repository:
#   m0206-combined.png  mission 2-6's briefing map as tools/briefing-maps of the pack's workspace draws it (1132 pixels a
#                       side), the picture the pack holds in maps.hda.
#   OPENING.mp4         the opening movie in HD (2560x1392), as the pack's movies are made from it. At 246.32 s the logo's
#                       mark stands alone on black, about 800 pixels wide; the main menu's painting has it at 100.
# Needs ffmpeg and Xcode's command line tools.
set -eu

if [ $# -ne 2 ]; then
    echo "sh editor_icon.sh <m0206-combined.png> <OPENING.mp4>" >&2
    exit 2
fi

tools=$(cd "$(dirname "$0")" && pwd)
source=$(cd "$tools/../.." && pwd)
made=$(mktemp -d "${TMPDIR:-/tmp}/editor-icon.XXXXXX")

ffmpeg -v error -y -ss 246.32 -i "$2" -vf "crop=1100:1100:710:40" -frames:v 1 "$made/mark.png"
clang -fobjc-arc -O1 -Wall -Wextra -framework AppKit -framework CoreImage "$tools/editor_icon.m" -o "$made/editor_icon"
"$made/editor_icon" "$1" "$made/mark.png" "$made"
iconutil --convert icns --output "$source/res/MCEditor.icns" "$made/MCEditor.iconset"
cp "$made/mainframe.ico" "$source/apps/MCEditor/res/mainframe.ico"
echo "Made both icons; the pictures they were made from are in $made."
