#!/bin/bash
# One build queue for every coding session on this PC.
#
# Several sessions can write code at the same time, each in its own worktree.
# The compiler cannot: two builds at once have frozen this PC and failed with
# file-lock errors. Every session therefore builds through this script. It
# gives out turns in arrival order, one target per turn, so a short test run
# from one session slips in between the targets of another session's long build.
#
# Usage (run from the root of your worktree, in Git Bash):
#   tools/agent_build.sh setup              configure build-rel, build the shared libraries
#   tools/agent_build.sh build TARGET...    build each target; stop at the first failure
#   tools/agent_build.sh test TARGET...     build each test program, then run it
#   tools/agent_build.sh run -- COMMAND...  run any other heavy command as one turn
#   tools/agent_build.sh status             show who has the turn and who is waiting
#
# Settings (environment variables):
#   BUILD_DIR   build folder inside the worktree       (default build-rel)
#   CONFIG      Release or Debug                       (default Release)
#   FAST=1      skip project references in `test`; only safe when the libraries
#               the test links are already built from the current sources
#   ALIEN_DEPS  folder with juce-src, clap-src, vst3sdk-src, arasdk-src and
#               abletonlink-src (default: build-deps beside the main checkout;
#               without it CMake downloads them into the build folder)
#   ALIEN_BUILD_QUEUE   queue folder (default: agent-build-queue in the shared
#               .git folder, so every worktree of this repository uses the same one)
#
# Start it in the background and read the log files it names; a turn can take
# a long time to arrive when other sessions are building.

set -u

BUILD_DIR="${BUILD_DIR:-build-rel}"
CONFIG="${CONFIG:-Release}"
STALE="${ALIEN_BUILD_QUEUE_STALE:-45}"   # seconds without a sign of life before a turn or a place in line is dropped
POLL="${ALIEN_BUILD_QUEUE_POLL:-2}"

common=$(cd "$(git rev-parse --git-common-dir 2>/dev/null)" 2>/dev/null && pwd) || { echo "agent_build: run this inside the repository"; exit 2; }
Q="${ALIEN_BUILD_QUEUE:-$common/agent-build-queue}"
mkdir -p "$Q/tickets"

here=$(pwd)
ticket=""
holding=0
beat_pid=""

fresh() {   # true when the file showed a sign of life within $STALE seconds
  [ -n "$(find "$1" -maxdepth 0 -newermt "$STALE seconds ago" 2>/dev/null)" ]
}

release() {
  [ -n "$beat_pid" ] && kill "$beat_pid" 2>/dev/null; beat_pid=""
  [ "$holding" -eq 1 ] && rm -rf "$Q/lock"; holding=0
  [ -n "$ticket" ] && rm -f "$ticket"; ticket=""
}
trap 'release' EXIT
trap 'release; exit 130' INT TERM

compiler_running() {
  tasklist 2>/dev/null | grep -qiE "^(cl|link|MSBuild)\.exe"
}

take_turn() {   # $1 = what the turn is for
  local what=$1 first waited=0
  ticket="$Q/tickets/$(date +%s%N)-$$-$RANDOM"
  printf '%s\n%s\n' "$here" "$what" > "$ticket"
  while :; do
    touch "$ticket"
    find "$Q/tickets" -type f ! -newermt "$STALE seconds ago" -delete 2>/dev/null   # sessions that died while waiting
    first=$(ls "$Q/tickets" | sort | head -1)
    if [ "$Q/tickets/$first" = "$ticket" ]; then
      # Only the head of the line may clear a dead holder, so two waiters never clear a live one.
      if [ -d "$Q/lock" ] && ! fresh "$Q/lock/heartbeat"; then
        sleep 1; fresh "$Q/lock/heartbeat" || rm -rf "$Q/lock"
      fi
      if mkdir "$Q/lock" 2>/dev/null; then
        holding=1
        touch "$Q/lock/heartbeat"
        printf '%s\n%s\n%s\n' "$here" "$what" "$(date +%T)" > "$Q/lock/owner"
        ( while kill -0 $$ 2>/dev/null; do touch "$Q/lock/heartbeat" 2>/dev/null || exit; sleep 5; done ) &
        beat_pid=$!
        rm -f "$ticket"; ticket=""
        break
      fi
    fi
    waited=$((waited + POLL))
    [ $((waited % 60)) -lt "$POLL" ] && [ "$waited" -ge 60 ] && echo "waiting for a turn ($((waited / 60)) min): $(head -2 "$Q/lock/owner" 2>/dev/null | tr '\n' ' ')"
    sleep "$POLL"
  done
  # A build started outside the queue (an older helper script, an IDE) still counts: wait for it.
  if [ -z "${ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK:-}" ]; then
    local quiet=0
    while [ $quiet -lt 3 ]; do
      if compiler_running; then quiet=0; else quiet=$((quiet + 1)); fi
      sleep 1
    done
  fi
  echo "turn: $what at $(date +%T)"
}

build_one() {   # $1 = target, $2 = extra MSBuild switch or empty; leaves the exit code in $code
  local target=$1 extra=${2:-} try
  mkdir -p "$BUILD_DIR/logs"
  log="$BUILD_DIR/logs/$target.log"
  for try in 1 2 3; do
    cmake --build "$BUILD_DIR" --config "$CONFIG" --target "$target" --parallel 1 -- -p:CL_MPCount=1 -nodeReuse:false $extra > "$log" 2>&1 </dev/null
    code=$?
    [ $code -eq 0 ] && break
    grep -qE "C1001|MSB6006" "$log" || break   # only a compiler crash is worth another try
  done
  echo "$target: build exit $code at $(date +%T) (log: $log)"
  [ $code -eq 0 ] || grep -E "error" "$log" | sort -u | head -20
  return $code
}

need_build_dir() {
  [ -f "$BUILD_DIR/CMakeCache.txt" ] || { echo "agent_build: $BUILD_DIR is not configured; run: tools/agent_build.sh setup"; exit 2; }
}

cmd=${1:-}; [ $# -gt 0 ] && shift

case "$cmd" in
  setup)
    main_checkout=$(dirname "$common")
    deps="${ALIEN_DEPS:-$main_checkout/build-deps}"
    flags=()
    if [ -d "$deps/juce-src" ]; then
      d=$(cd "$deps" && pwd -W 2>/dev/null || pwd)
      for pair in JUCE:juce-src CLAP:clap-src VST3SDK:vst3sdk-src ARASDK:arasdk-src ABLETONLINK:abletonlink-src; do
        [ -d "$deps/${pair#*:}" ] && flags+=("-DFETCHCONTENT_SOURCE_DIR_${pair%%:*}=$d/${pair#*:}")
      done
      echo "dependencies: $d"
    else
      echo "dependencies: none at $deps, CMake will download them"
    fi
    mkdir -p "$BUILD_DIR/logs"
    take_turn "configure"
    cmake -S . -B "$BUILD_DIR" -G "${ALIEN_GENERATOR:-Visual Studio 18 2026}" -A x64 -DBUILD_TESTING=ON -DALIEN_BUILD_TEST_PLUGIN=ON \
      -DALIEN_SHARED_JUCE=ON -DALIEN_PLUGINHOST_ARA=ON "${flags[@]}" > "$BUILD_DIR/logs/configure.log" 2>&1 </dev/null
    code=$?; release
    echo "configure exit $code at $(date +%T) (log: $BUILD_DIR/logs/configure.log)"
    [ $code -eq 0 ] || { tail -20 "$BUILD_DIR/logs/configure.log"; exit 1; }
    for target in AlienJuceShared AlienHostToolsJuceShared; do
      take_turn "build $target"; build_one "$target"; rc=$?; release
      [ $rc -eq 0 ] || exit 1
    done
    ;;

  build)
    [ $# -gt 0 ] || { echo "agent_build: name at least one target"; exit 2; }
    need_build_dir
    for target in "$@"; do
      take_turn "build $target"; build_one "$target"; rc=$?; release
      [ $rc -eq 0 ] || exit 1
    done
    ;;

  test)
    [ $# -gt 0 ] || { echo "agent_build: name at least one test program"; exit 2; }
    need_build_dir
    extra=""; [ -n "${FAST:-}" ] && extra="-p:BuildProjectReferences=false"
    failed=0
    for target in "$@"; do
      take_turn "test $target"
      stamp="$BUILD_DIR/logs/$target.stamp"; touch "$stamp"
      exe="$BUILD_DIR/$CONFIG/$target.exe"
      if build_one "$target" "$extra"; then
        # A program older than the stamp was not rebuilt; running it would test old code.
        if [ "$exe" -nt "$stamp" ]; then
          "$exe"; rc=$?; echo "$target: test exit $rc"; [ $rc -eq 0 ] || failed=1
        elif [ -f "$exe" ]; then
          echo "$target: already up to date, running it"; "$exe"; rc=$?; echo "$target: test exit $rc"; [ $rc -eq 0 ] || failed=1
        else
          echo "$target: no program at $exe, not run"; failed=1
        fi
      else
        failed=1
      fi
      release
    done
    exit $failed
    ;;

  run)
    [ "${1:-}" = "--" ] && shift
    [ $# -gt 0 ] || { echo "agent_build: give a command after --"; exit 2; }
    take_turn "run $1"
    "$@"; rc=$?
    release
    exit $rc
    ;;

  status)
    if [ -d "$Q/lock" ]; then
      if fresh "$Q/lock/heartbeat"; then echo "has the turn:"; else echo "has the turn (no sign of life for over $STALE s; the next in line will clear it):"; fi
      sed 's/^/  /' "$Q/lock/owner" 2>/dev/null
    else
      echo "nobody has the turn"
    fi
    n=0
    for t in $(ls "$Q/tickets" 2>/dev/null | sort); do
      n=$((n + 1)); echo "waiting $n: $(tr '\n' ' ' < "$Q/tickets/$t")"
    done
    [ $n -eq 0 ] && echo "nobody is waiting"
    compiler_running && echo "a compiler is running on this PC"
    exit 0
    ;;

  *)
    sed -n '2,31p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
