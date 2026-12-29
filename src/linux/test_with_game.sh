#!/bin/bash
# Port-only (the personal build): what the online Linux run leaves out, having none of the game's files: the recorded
# battles, the game started and a battle played without a graphics card, pictures to look at, and the whole suite. For a
# Linux machine of one's own, once in a while: src/linux/TESTING.md says how.
#
#   src/linux/test_with_game.sh [--game <folder>] [--build <folder>] [--out <folder>] [battles] [play] [pictures] [suite]
#
# Without a part named, all four. The game is a copy of --game's folder, which stays as it is, or fetched as a first start
# fetches it, in a folder of its own, deleted at the end with all else the tests made. What's left is in --out (by default
# linux-game-results, here): what each part said, and the pictures. They have the game's texts and art in them, so they
# aren't to be put anywhere public.
set -euo pipefail

SCREEN="-screen 0 1920x1080x24"
FETCH_SECONDS=1800
PLAY_SECONDS=600
# What a battle's test takes at most, about: more of them at once than the memory holds stop the machine.
TEST_MEGABYTES=2500
# Mesa's Vulkan that draws on the processor: the only one of a computer without a graphics card. Older Mesa has the
# processor's name in the file's.
SOFTWARE_DRIVERS=(/usr/share/vulkan/icd.d/lvp_icd.json /usr/share/vulkan/icd.d/lvp_icd.x86_64.json)

# The tests whose results were recorded on the Mac and hold on Windows, and a match: a battle that ends otherwise here
# breaks matches between the systems.
BATTLES=("battle apart:" "matches the recorded" "recorded frames" "on the scripted orders" "two games play a LAN match"
  "the battle's maths comes out the same" "the HUD tour drives 1998's")

usage() {
  echo "Usage: $0 [--game <folder>] [--build <folder>] [--out <folder>] [battles] [play] [pictures] [suite]" >&2
  exit 2
}

fail() {
  echo "$0: $1" >&2
  exit 1
}

repository=$(cd "$(dirname "$0")/../.." && pwd)
build=$repository/src/linux/build
out=$PWD/linux-game-results
game=
parts=()

while [ $# -gt 0 ]; do
  case "$1" in
    --game | --build | --out)
      [ $# -ge 2 ] || usage
      folder=$(realpath -m "$2")

      case "$1" in
        --game) game=$folder ;;
        --build) build=$folder ;;
        --out) out=$folder ;;
      esac

      shift 2
      ;;
    battles | play | pictures | suite)
      parts+=("$1")
      shift
      ;;
    *) usage ;;
  esac
done

# The quick ones first: they say within minutes whether the long one is worth its hours.
[ ${#parts[@]} -gt 0 ] || parts=(battles play pictures suite)

for program in xvfb-run python3 unshare sudo; do
  command -v "$program" > /dev/null || fail "$program isn't here: src/linux/TESTING.md has what to install"
done

for program in mc_tests MCRedux; do
  [ -x "$build/$program" ] || fail "no $program in $build: build it first (BUILDING.md)"
done

[ -z "$game" ] || [ -d "$game" ] || fail "no folder $game"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
scratch=$work/tests
mkdir -p "$scratch" "$out"
# The tests read a few of the repository's files.
cd "$repository"
export SDL_AUDIO_DRIVER=dummy
fits=$(($(awk '/^MemTotal:/ { print $2 }' /proc/meminfo) / 1024 / TEST_MEGABYTES))
jobs=$(nproc)
# (One more process runs the tests that share one, beside the jobs.)
[ "$fits" -gt "$jobs" ] || jobs=$((fits > 2 ? fits - 1 : 1))
given=$game
game=$work/game

if [ -n "$given" ]; then
  # The game takes in an update that waits in its folder, and the editor's tests write maps there.
  cp -a --reflink=auto "$given" "$game"
else
  # By the game's own updater's code: the signed list, then each file held to it. The game's files alone, no HD art.
  echo "== The game's files"
  TMPDIR=$scratch timeout "$FETCH_SECONDS" "$build/mc_tests" \
    --only "tool: --content-install installs a release's content from a host folder" \
    --content-install "$game" --content-sets game > "$out/fetch.txt" 2>&1 || fail "they can't be fetched: $out/fetch.txt"
  echo "$(find "$game" -type f | wc -l) files, $(du -sm "$game" | cut -f1) MB"
fi

# The three movies the game starts and ends with would play in the tests, which wait for its screens.
find "$game" -type f \( -iname 'logos1.smk' -o -iname 'opening.smk' -o -iname 'closing.smk' \) -delete

# Runs mc_tests with the arguments given, on a screen without a monitor.
on_screen() {
  TMPDIR=$scratch xvfb-run -a -s "$SCREEN" "$build/mc_tests" --game "$game" --missing-game fail "$@"
}

# Runs the tests of the names given (every one without), what they said kept as $1.txt.
run_tests() {
  local said=$out/$1.txt code=0
  shift
  on_screen --jobs "$jobs" "$@" > "$said" 2>&1 || code=$?
  python3 -I scripts/ci/failed_tests.py "$said" || return 1
  return "$code"
}

battles() {
  run_tests battles "${BATTLES[@]}"
}

suite() {
  run_tests suite
}

# The game itself as a player starts it, but for its battle, the benchmark's, which ends by itself, on a computer without a
# graphics card: Mesa's Vulkan is turned down, and the game's own renderer draws. With no network, so that nothing here
# reaches the game's services.
play() {
  local said=$out/play code=0 driver='' file
  mkdir -p "$said" "$scratch/player"
  for file in "${SOFTWARE_DRIVERS[@]}"; do [ ! -f "$file" ] || driver=$file; done
  [ -n "$driver" ] || { echo "none of ${SOFTWARE_DRIVERS[*]} (the package mesa-vulkan-drivers)"; return 1; }
  # shellcheck disable=SC2024 # What it says is this user's to write.
  sudo unshare --net -- sudo -u "$(id -un)" env SDL_AUDIO_DRIVER=dummy TMPDIR="$scratch" \
    VK_DRIVER_FILES="$driver" xvfb-run -a -s "$SCREEN" timeout "$PLAY_SECONDS" "$build/MCRedux" \
    --data "$game" --user "$scratch/player" -benchmark clear,day,hd > "$said/said.txt" 2>&1 || code=$?
  # The user folder's own logs, beside what the program said.
  find "$scratch/player" -name '*.txt' -exec cp {} "$said/" \; || return 1
  grep -hE "turned down|MCDisplay: renderer|MCRedux benchmark" "$said"/*.txt | sort -u || echo "it named no renderer"
  [ "$code" -eq 0 ] || { echo "it ended with $code"; return 1; }
  grep -qh "MCDisplay: renderer software" "$said"/*.txt || { echo "the game's own renderer didn't draw"; return 1; }
}

# The menus, the battle and the cursors, to look at beside a Mac's or a PC's of the same three.
pictures() {
  local to=$out/pictures code=0
  on_screen --only "tool: --sharp-menus pictures the menus with HD art on or off" \
    --sharp-menus "$to/menus" --hd-original 1 --window 1920x1080 > "$out/pictures.txt" 2>&1 || code=1
  on_screen --only "tool: --battle-shots shoots CLASSIC's battle interface, page by page" \
    --battle-shots "$to/battle" >> "$out/pictures.txt" 2>&1 || code=1
  on_screen --only "tool: --hd-cursors pictures the cursors beside the original" \
    --hd-cursors "$scratch/no-pack" --shots "$to/cursors" >> "$out/pictures.txt" 2>&1 || code=1
  echo "$(find "$to" -name '*.png' | wc -l) pictures in $to"
  return "$code"
}

failed=()

for part in "${parts[@]}"; do
  echo "== $part"
  start=$SECONDS
  "$part" || failed+=("$part")
  echo "($(((SECONDS - start) / 60)) min $(((SECONDS - start) % 60)) s)"
done

echo "== What they said is in $out"
[ ${#failed[@]} -eq 0 ] || fail "failed: ${failed[*]}"
echo "All passed: ${parts[*]}"
