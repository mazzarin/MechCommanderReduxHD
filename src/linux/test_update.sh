#!/bin/sh
# Port-only (the personal build): the AppImage src/linux/appimage.sh packed, put in place of an older one by the game's
# updater and started by RESTART, on this machine: what MCAppImage's own tests, with scripts for AppImages, can't show.
#
#   xvfb-run -a src/linux/test_update.sh <AppImage> <mc_tests> <appimage.sh's work folder>
#
# The older version is the same AppImage with the tests' program in the game's place, as the game doesn't get to its
# menus without its files (mc_tests' tool "--update-to", tests/AppImageTests.cpp: the game's updater, a release hosted
# on this machine and signed with a test's keys). The newer is the AppImage as given: tried, put in place and started,
# where it finds two copies beside its file, which only look like the game's, and asks which to play. It asks in its own
# window, which nothing here could read, so it's kept from opening one, and a stand-in for zenity, which shows the
# question then, notes what it was asked and given, and answers Quit.
#
# As Steam starts it, too: from a process that waits for it, with an overlay and older libraries for the game alone; and
# with no FUSE, as in Steam's container, where a player starts it with --appimage-extract-and-run.
#
# Each case has a folder of its own, with a home and a temporary folder in it, so that every mount, unpacked copy and
# process it leaves can be told. Needs FUSE's helper (fusermount3), a C compiler for the overlay's stand-in, and sudo
# without a password: to have the system forget what it read of the older file, and to take /dev/fuse from a program.
set -eu

if [ $# -ne 3 ]; then
  echo "Usage: $0 <AppImage> <mc_tests> <appimage.sh's work folder>" >&2
  exit 2
fi

new=$(realpath "$1")
tests=$(realpath "$2")
tools=$(realpath "$3")
work=$(mktemp -d)
name="Redux HD.AppImage"
tool="tool: --update-to puts the AppImage it names in place of the one this runs from, then starts it"
is_in="update: Version 0.2.2 is in. Restart to play it."
case=setup
log=/dev/null
game=
# How the next case is started: by AppImageLauncher, by Steam, and with /dev/fuse there.
target=
steam=
fuse=yes
# Seconds: for an update to end, for a program to start, and for what one left to go.
update_time=150
start_time=60
end_time=10
# How long the download is held open after its last byte, in milliseconds: less than a try waits for it (two seconds:
# MCAppImage::MCWaits), and more.
held_moment=1000
held_long=6000
# How long a version that never answers is waited for, in milliseconds.
hung_answer=4000
# A name none of SDL's renderers has, so the game's own window for the question can't open (MCFirstStart.h).
no_renderer=none
# How a starter that can't start its program ends, and the map command when it isn't told what to do (MapCommand.h).
not_started=127
map_not_told=2

fail() {
  echo "FAILED: $case: $1" >&2
  echo "--- its log" >&2
  cat "$log" >&2
  echo "--- processes" >&2
  ps -eo pid,ppid,pgid,args | grep -F "$work" | grep -vF grep >&2 || true
  echo "--- mounts" >&2
  grep -F "$work" /proc/mounts >&2 || true
  exit 1
}

# says_build <command>...: the build the AppImage that command starts says, once it has ended well.
says_build() {
  said=$("$@" --starts) || fail "it ended with $?, not well: $*"
  printf '%s\n' "$said" | tail -1
}

# refuses <command>...: the AppImage that command starts says that nothing can mount it, and ends. One that hangs until
# it's stopped (timeout's 124) doesn't.
refuses() {
  code=0
  said=$("$@" --starts 2>&1) || code=$?
  [ "$code" -eq "$not_started" ] || fail "it ended with $code where nothing can mount it: $said"
  printf '%s\n' "$said" | grep -qF "Cannot mount AppImage" || fail "it doesn't say that it can't be mounted: $said"
}

# Whatever a case that failed left running.
stop_all() {
  pkill -KILL -f "$work" || true
}
trap stop_all EXIT

# within <seconds> <command>...: whether the command succeeds before then.
within() {
  tries=$(($1 * 10))
  shift

  until "$@"; do
    tries=$((tries - 1))
    [ "$tries" -gt 0 ] || return 1
    sleep 0.1
  done
}

# find_game <process>: sets game to the program in the AppImage, that process or one it started; false when none runs.
find_game() {
  if [ "$(basename "$(readlink "/proc/$1/exe" 2>/dev/null)")" = MCRedux ]; then
    game=$1
    return 0
  fi

  for child in $(pgrep -P "$1"); do
    find_game "$child" && return 0
  done

  return 1
}

# The new version runs: its program is the one in the AppImage given.
new_runs() {
  find_game "$started" && cmp -s "/proc/$game/exe" "$work/new/usr/bin/MCRedux"
}

mounts() {
  grep -F "$folder/tmp/.mount_" /proc/mounts | cut -d ' ' -f 2
}

# The mount there was is gone, and one is there (the new version's).
one_new_mount() {
  [ "$(mounts | wc -l)" -eq 1 ] && [ "$(mounts)" != "$old_mount" ]
}

no_mounts() {
  [ -z "$(mounts)" ]
}

no_processes() {
  ! pgrep -f "$folder/" > /dev/null
}

# Neither what a starter unpacked nor the folder it mounted at is there, nor a try's.
no_leftovers() {
  [ -z "$(find "$folder/tmp" -maxdepth 1 \( -name 'appimage_extracted_*' -o -name '.mount_*' -o \
    -name 'mcredux-try-*' \))" ]
}

gone() {
  ! kill -0 "$1" 2>/dev/null
}

# without_fuse <command>...: runs it as this user where /dev/fuse isn't FUSE's.
without_fuse() {
  # shellcheck disable=SC2016 # The inner shell's own.
  sudo unshare --mount sh -c 'mount --bind /dev/null /dev/fuse; user=$1; shift
    exec setpriv --reuid "$user" --regid "$user" --init-groups "$@"' sh "$(id -u)" "$@"
}

# What's beside the AppImage, a name a line.
beside() {
  (cd "$folder/apps" && LC_ALL=C find . -mindepth 1 -maxdepth 1 | sed 's/..//' | LC_ALL=C sort)
}

# given <name> <value> <file>: the variable is that in a list of them, a line each.
given() {
  grep -qxF "$1=$2" "$3"
}

# begin <case> mounted|unpacked|by-variable <AppImage to update to> [the tool's switches]: the older version started,
# until its update has ended. By variable: unpacked too, by APPIMAGE_EXTRACT_AND_RUN in place of the switch.
begin() {
  case=$1
  opened=$2
  next=$3
  shift 3
  echo "== $case"
  folder=$work/case-$case
  log=$folder/log
  app=$folder/apps/$name
  mkdir -p "$folder/home" "$folder/tmp"

  for copy in "Game A" "Game B"; do
    mkdir -p "$folder/apps/$copy"
    : > "$folder/apps/$copy/SYSTEM.CFG"
    : > "$folder/apps/$copy/MCX.EXE"
  done

  cp "$work/old.AppImage" "$app"
  set -- --only "$tool" --update-to "$next" --update-build "$build" --update-go "$folder/go" "$@"
  unpack=

  case $opened in
    unpacked) set -- --appimage-extract-and-run "$@" ;;
    by-variable)
      opened=unpacked
      unpack=yes
      ;;
  esac

  set -- "$app" "$@"
  [ -z "$steam" ] || set -- "$work/steam/reaper" "$folder/session" "$@"
  set -- env HOME="$folder/home" XDG_DATA_HOME="$folder/home/.local/share" XDG_CONFIG_HOME="$folder/home/.config" \
    TMPDIR="$folder/tmp" PATH="$work/bin:$PATH" DISPLAY="$DISPLAY" XAUTHORITY="${XAUTHORITY-}" \
    SDL_AUDIO_DRIVER=dummy SDL_RENDER_DRIVER="$no_renderer" MC_TEST_HUNG="$folder/hung" MC_TEST_BOX="$folder/box" \
    ${target:+"TARGET_APPIMAGE=$app"} ${unpack:+APPIMAGE_EXTRACT_AND_RUN=1} \
    ${steam:+"STEAM_RUNTIME=$runtime" "LD_LIBRARY_PATH=$libraries" "LD_PRELOAD=$overlay"} "$@"

  if [ "$fuse" = yes ]; then
    (cd "$folder" && exec "$@") > "$log" 2>&1 &
  else
    (cd "$folder" && without_fuse "$@") > "$log" 2>&1 &
  fi

  started=$!
  within "$update_time" grep -q '^update: ' "$log" || fail "the update didn't end"
  grep -q "^from: $opened " "$log" || fail "it isn't known to be $opened"
  find_game "$started" || fail "the older version doesn't run"
  old_game=$game
  old_mount=$(mounts)
  old_copies=0
  [ "$opened" = mounted ] || old_copies=1
}

# After an update that worked: the file is the new one, the older version plays on without it, and RESTART starts the
# new one in the same process, with nothing of the older left. The new one has all it needs, and leaves nothing either.
restarts() {
  grep -qF "$is_in" "$log" || fail "the new version isn't in"
  cmp "$app" "$new" || fail "the file isn't the new version's"
  [ -x "$app" ] || fail "the new version may not be run"
  [ "$(beside)" = "$kept" ] || fail "something was left beside the AppImage: $(beside)"
  # Read from the disk again, not from what the system kept of it.
  sync
  echo 3 | sudo tee /proc/sys/vm/drop_caches > /dev/null
  : > "$folder/go"
  within "$start_time" new_runs || fail "RESTART didn't start the new version"
  grep -qF "still whole" "$log" || fail "the older version didn't play on"

  if [ "$opened" = mounted ]; then
    [ "$game" = "$old_game" ] || fail "the new version is another process ($game, not $old_game)"
    within "$end_time" one_new_mount || fail "the older version's mount is still there"
  else
    kill -0 "$old_game" || fail "the older version's process ended, and the game with it to who started it"
  fi

  within "$start_time" test -e "$folder/box" || fail "the new version doesn't ask which copy to play"

  for copy in "Game A" "Game B"; do
    grep -qF "$folder/apps/$copy" "$folder/box" || fail "the new version doesn't find $copy beside its file"
  done

  [ -z "$steam" ] || as_steam_has_it
  : > "$folder/box.quit"
  within "$end_time" gone "$game" || fail "the new version didn't end"
  code=0
  wait "$started" || code=$?
  [ "$code" -eq 0 ] || fail "it ended with $code"
  [ -z "$steam" ] || [ "$(cat "$folder/session")" = 0 ] || fail "Steam's process heard $(cat "$folder/session")"
  ends
}

# The new version still has Steam's hold, overlay and libraries; what it opens has neither of the last two.
as_steam_has_it() {
  [ ! -e "$folder/session" ] || fail "Steam's process thinks the game has ended"
  grep -qF "$work/steam/ubuntu12_64/gameoverlayrenderer.so" "/proc/$game/maps" || fail "the overlay isn't in the game"
  tr '\0' '\n' < "/proc/$game/environ" > "$folder/variables"
  given LD_PRELOAD "$overlay" "$folder/variables" || fail "RESTART lost the overlay"
  given LD_LIBRARY_PATH "$libraries" "$folder/variables" || fail "RESTART lost Steam's libraries"
  ! grep "^LD_PRELOAD=" "$folder/box.variables" || fail "zenity has the overlay"
  given LD_LIBRARY_PATH /opt/mine "$folder/box.variables" || fail "zenity has Steam's libraries, or lost the player's"
}

# Nothing of the case still runs, is mounted or is unpacked.
ends() {
  within "$end_time" no_mounts || fail "a mount is left"
  within "$end_time" no_processes || fail "a process is left"
  within "$end_time" no_leftovers || fail "something was left in the temporary folder: $(ls -A "$folder/tmp")"
}

# After a new version that never answered: it's gone with what it started and unpacked, and the older version is as it
# was. From Steam, it was tried with Steam's overlay and libraries, which RESTART would have started it with.
refused() {
  grep -qF "update: The update failed: Version 0.2.2 doesn't run on this Linux. You can still play 0.2.1." "$log" ||
    fail "the update didn't say so"
  cmp "$app" "$work/old.AppImage" || fail "the older version's file changed"
  [ "$(beside)" = "$kept" ] || fail "something was left beside the AppImage: $(beside)"
  [ "$(wc -w < "$folder/hung")" -eq 2 ] || fail "the new version wasn't started"

  while read -r hung helper; do
    within "$end_time" gone "$hung" || fail "process $hung, the new version's, still runs"
    within "$end_time" gone "$helper" || fail "process $helper, which the new version started, still runs"
  done < "$folder/hung"

  if [ -n "$steam" ]; then
    given LD_PRELOAD "$overlay" "$folder/hung.variables" || fail "the new version was tried without Steam's overlay"
    given LD_LIBRARY_PATH "$libraries" "$folder/hung.variables" ||
      fail "the new version was tried without Steam's libraries"
  fi

  # While it plays on, the older version's own mount or unpacked copy is all there is.
  within "$end_time" same_mounts || fail "the new version's mount is still there"
  [ "$(unpacked_copies)" -eq "$old_copies" ] || fail "what the new version unpacked is left"
  : > "$folder/go"
  within "$start_time" gone "$started" || fail "the older version didn't end"
  wait "$started" || fail "the older version didn't play on"
  ends
}

same_mounts() {
  [ "$(mounts)" = "$old_mount" ]
}

unpacked_copies() {
  find "$folder/tmp" -name 'appimage_extracted_*' | wc -l
}

# pack <program> <output>: the AppImage given, with another program in the game's place.
pack() {
  cp "$1" "$work/new/usr/bin/MCRedux.other"
  chmod 755 "$work/new/usr/bin/MCRedux.other"
  mv "$work/new/usr/bin/MCRedux" "$work/MCRedux"
  mv "$work/new/usr/bin/MCRedux.other" "$work/new/usr/bin/MCRedux"
  ARCH=x86_64 "$tools/appimagetool" --appimage-extract-and-run --no-appstream --runtime-file "$tools/starter" \
    "$work/new" "$2" > "$work/pack.log" 2>&1 || { cat "$work/pack.log" >&2; exit 1; }
  mv "$work/MCRedux" "$work/new/usr/bin/MCRedux"
  chmod 755 "$2"
}

kept=".$name.lock
Game A
Game B
$name"

mkdir -p "$work/bin" "$work/steam/ubuntu12_64"
cat > "$work/bin/zenity" <<'EOF'
#!/bin/sh
# The question's words and variables noted, then the last button's words, Quit, once it's to be answered.
if [ "$1" = --version ]; then
  echo 4.0.1
  exit
fi

env > "$MC_TEST_BOX.variables"
printf '%s\n' "$@" > "$MC_TEST_BOX.words"
mv "$MC_TEST_BOX.words" "$MC_TEST_BOX"

while [ ! -e "$MC_TEST_BOX.quit" ]; do
  sleep 0.1
done

for word; do
  last=$word
done

echo "$last"
exit 1
EOF
cat > "$work/steam/reaper" <<'EOF'
#!/bin/sh
# reaper <file> <command>...: starts a game as Steam does, and notes in the file how it ended, once it has.
session=$1
shift
code=0
"$@" || code=$?
echo "$code" > "$session"
exit "$code"
EOF
chmod 755 "$work/bin/zenity" "$work/steam/reaper"
echo 'int mc_test_overlay;' | cc -shared -fPIC -x c -o "$work/steam/ubuntu12_64/gameoverlayrenderer.so" -
# As Steam writes them: its overlay for both kinds of program, one of which any program is told isn't its own; its
# libraries, here with a folder of the player's among them.
overlay=:$work/steam/ubuntu12_32/gameoverlayrenderer.so:$work/steam/ubuntu12_64/gameoverlayrenderer.so
runtime=$work/steam/ubuntu12_32/steam-runtime
libraries=$runtime/pinned_libs_64:/opt/mine:$runtime/lib/x86_64-linux-gnu:$runtime/usr/lib

echo "== the AppImage: $new"
# With limits: a start that fails where no terminal is shows a box, which waits to be answered.
build=$(says_build timeout "$start_time" "$new")
unpacked=$(says_build timeout "$start_time" "$new" --appimage-extract-and-run)
echo "build $build, mounted; $unpacked, unpacked"
[ -n "$build" ] && [ "$build" = "$unpacked" ] || fail "it doesn't say its build"
code=0
said=$(timeout "$start_time" "$new" --map) || code=$?
[ "$code" -eq "$map_not_told" ] || fail "the map editor's program ended with $code: $said"
echo "$said" | grep -q "Say what to do with the map." || fail "the map editor's program doesn't start"

# Where nothing can mount it, it says so and ends.
refuses env PATH=/nowhere /usr/bin/timeout "$start_time" "$new"
echo "without fusermount3 it says: $said"
refuses without_fuse timeout "$start_time" "$new"
echo "without /dev/fuse it says: $said"
mkdir "$work/tmp"
unpacked=$(says_build without_fuse env TMPDIR="$work/tmp" timeout "$start_time" "$new" --appimage-extract-and-run)
[ "$build" = "$unpacked" ] || fail "it doesn't start unpacked, without /dev/fuse"
[ -z "$(ls -A "$work/tmp")" ] || fail "an unpacked start left $(ls -A "$work/tmp")"

(cd "$work" && "$new" --appimage-extract > /dev/null && mv squashfs-root new)
strip --strip-all -o "$work/tests" "$tests"
pack "$work/tests" "$work/old.AppImage"
cat > "$work/hangs" <<'EOF'
#!/bin/sh
# A version that never says its build and doesn't end when told to, nor does what it starts.
trap '' TERM
env > "$MC_TEST_HUNG.variables"
sleep 1000 &
echo "$$ $!" > "$MC_TEST_HUNG"

while :; do
  sleep 1000
done
EOF
pack "$work/hangs" "$work/hangs.AppImage"

begin mounted mounted "$new"
restarts

begin unpacked unpacked "$new"
restarts

# Another program still has the download open for writing as it's to be tried: Linux won't run it until it's closed.
begin held-a-moment mounted "$new" --update-held "$held_moment"
! grep '^first: ' "$log" || fail "the try didn't wait"
restarts

begin held-too-long mounted "$new" --update-held "$held_long"
grep -F "first: The update failed: the new version couldn't be tried (Text file busy)." "$log" ||
  fail "the update didn't say what held it"
restarts

# AppImageLauncher leaves the name of the file it opened to what it starts, which a starter opens in place of its own.
target=yes
begin through-a-launcher mounted "$new"
restarts
target=

# From Steam's library; then as in its container, which has no FUSE, with the switch in the launch options.
steam=yes
begin steam mounted "$new"
restarts
fuse=
begin steam-unpacked unpacked "$new"
restarts
steam=

begin no-fuse by-variable "$new"
restarts
fuse=yes

steam=yes
begin hangs mounted "$work/hangs.AppImage" --update-answer "$hung_answer"
refused
steam=

begin hangs-unpacked unpacked "$work/hangs.AppImage" --update-answer "$hung_answer"
refused

trap - EXIT
rm -rf "$work"
echo "Every update went as it should."
