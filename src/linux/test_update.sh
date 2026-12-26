#!/bin/sh
# Port-only (the personal build): the AppImage src/linux/appimage.sh packed, put in place of an older one by the game's
# updater and started by RESTART, on this machine: what MCAppImage's own tests, with scripts for AppImages, can't show.
#
#   xvfb-run -a src/linux/test_update.sh <AppImage> <mc_tests> <appimage.sh's work folder>
#
# The older version is the same AppImage with the tests' program in the game's place, as the game doesn't get to its
# menus without its files (mc_tests' tool "--update-to", tests/AppImageTests.cpp: the game's updater, a release hosted
# on this machine and signed with a test's keys). The newer is the AppImage as given: tried, put in place and started,
# where it finds no copy of the game and asks for one.
#
# Each case has a folder of its own, with a home and a temporary folder in it, so that every mount, unpacked copy and
# process it leaves can be told. Needs FUSE's helper (fusermount3), and sudo without a password, to have the system
# forget what it read of the older file.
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

# The starters took away what they unpacked and the folders they mounted at.
no_leftovers() {
  [ -z "$(find "$folder/tmp" -maxdepth 1 \( -name 'appimage_extracted_*' -o -name '.mount_*' \))" ]
}

gone() {
  ! kill -0 "$1" 2>/dev/null
}

# begin <case> mounted|unpacked <AppImage to update to> [the tool's switches]: the older version started, until its
# update has ended.
begin() {
  case=$1
  opened=$2
  next=$3
  shift 3
  echo "== $case"
  folder=$work/$case
  log=$folder/log
  mkdir -p "$folder/home" "$folder/tmp" "$folder/apps"
  app=$folder/apps/$name
  cp "$work/old.AppImage" "$app"
  set -- --only "$tool" --update-to "$next" --update-build "$build" --update-go "$folder/go" "$@"

  if [ "$opened" = unpacked ]; then
    set -- --appimage-extract-and-run "$@"
  fi

  (
    cd "$folder"
    exec env HOME="$folder/home" XDG_DATA_HOME="$folder/home/.local/share" XDG_CONFIG_HOME="$folder/home/.config" \
      TMPDIR="$folder/tmp" MC_TEST_HUNG="$folder/hung" ${target:+"TARGET_APPIMAGE=$app"} "$app" "$@"
  ) > "$log" 2>&1 &
  started=$!
  within "$update_time" grep -q '^update: ' "$log" || fail "the update didn't end"
  grep -q "^from: $opened " "$log" || fail "it isn't known to be $opened"
  find_game "$started" || fail "the older version doesn't run"
  old_game=$game
  old_mount=$(mounts)
}

# After an update that worked: the file is the new one, the older version plays on without it, and RESTART starts the
# new one in the same process, with nothing of the older left.
restarts() {
  grep -qF "$is_in" "$log" || fail "the new version isn't in"
  cmp "$app" "$new" || fail "the file isn't the new version's"
  [ -x "$app" ] || fail "the new version may not be run"
  [ "$(cd "$folder/apps" && ls -A | LC_ALL=C sort)" = ".$name.lock
$name" ] || fail "something was left beside the AppImage: $(ls -A "$folder/apps")"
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

  # It has a window by now, or has stopped for want of something.
  sleep 3
  kill -0 "$game" || fail "the new version ended by itself"
  kill -KILL "$game"
  ends
  within "$end_time" no_leftovers || fail "something was left in the temporary folder: $(ls -A "$folder/tmp")"
}

# Nothing of the case still runs or is mounted.
ends() {
  wait "$started" || true
  within "$end_time" no_mounts || fail "a mount is left"
  within "$end_time" no_processes || fail "a process is left"
}

# After a new version that never answered: it's gone with what it started, and the older version is as it was.
refused() {
  grep -qF "update: The update failed: Version 0.2.2 doesn't run on this Linux. You can still play 0.2.1." "$log" ||
    fail "the update didn't say so"
  cmp "$app" "$work/old.AppImage" || fail "the older version's file changed"
  [ "$(cd "$folder/apps" && ls -A | LC_ALL=C sort)" = ".$name.lock
$name" ] || fail "something was left beside the AppImage: $(ls -A "$folder/apps")"
  [ "$(wc -w < "$folder/hung")" -eq 2 ] || fail "the new version wasn't started"

  for hung in $(cat "$folder/hung"); do
    within "$end_time" gone "$hung" || fail "process $hung of the new version still runs"
  done

  # The older version's own mount is all there is, while it plays on.
  within "$end_time" same_mounts || fail "the new version's mount is still there"
  : > "$folder/go"
  within "$start_time" gone "$started" || fail "the older version didn't end"
  wait "$started" || fail "the older version didn't play on"
  ends

  # What a hung version unpacked stays there: its starter, which takes it away, was ended with it.
  no_leftovers || echo "   left in the temporary folder: $(cd "$folder/tmp" && du -sh appimage_extracted_* .mount_*)"
}

same_mounts() {
  [ "$(mounts)" = "$old_mount" ]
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

echo "== the AppImage: $new"
# With limits: a start that fails where no terminal is shows a box, which waits to be answered.
build=$(timeout "$start_time" "$new" --starts | tail -1)
unpacked=$(timeout "$start_time" "$new" --appimage-extract-and-run --starts | tail -1)
echo "build $build, mounted; $unpacked, unpacked"
[ -n "$build" ] && [ "$build" = "$unpacked" ] || fail "it doesn't say its build"
said=$(timeout "$start_time" "$new" --map) || true
echo "$said" | grep -q "Say what to do with the map." || fail "the map editor's program doesn't start"

# Where nothing can mount it, it says so and ends.
if said=$(PATH=/nowhere /usr/bin/timeout "$start_time" "$new" --starts 2>&1); then
  fail "it started with no way to mount it: $said"
fi

[ -n "$said" ] || fail "it doesn't say that it can't be mounted"
echo "without fusermount3 it says: $said"

(cd "$work" && "$new" --appimage-extract > /dev/null && mv squashfs-root new)
strip --strip-all -o "$work/tests" "$tests"
pack "$work/tests" "$work/old.AppImage"
cat > "$work/hangs" <<'EOF'
#!/bin/sh
# A version that never says its build and doesn't end when told to, nor does what it starts.
trap '' TERM
sleep 1000 &
echo "$$ $!" > "$MC_TEST_HUNG"

while :; do
  sleep 1000
done
EOF
pack "$work/hangs" "$work/hangs.AppImage"

target=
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

begin hangs mounted "$work/hangs.AppImage" --update-answer "$hung_answer"
refused

begin hangs-unpacked unpacked "$work/hangs.AppImage" --update-answer "$hung_answer"
refused

trap - EXIT
rm -rf "$work"
echo "Every update went as it should."
