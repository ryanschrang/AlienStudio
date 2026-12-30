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
#               without it CMake downloads them into the build folder). A folder that
#               is not a git checkout of the GIT_TAG in CMakeLists.txt is reported
#               and not used; CMake downloads that one.
#   ALIEN_BUILD_QUEUE   queue folder (default: agent-build-queue in the shared
#               .git folder, so every worktree of this repository uses the same one)
#   ALIEN_BUILD_QUEUE_IDLE_COMPILER   seconds a compiler that the turn did not
#               start may show no change in CPU time before the queue stops
#               waiting for it (default 300; 0 = wait for it however long)
#   ALIEN_BUILD_QUEUE_COMPILER_SAMPLE   seconds between two readings of the
#               compilers' CPU time while a turn waits for them (default 30)
#   ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK=1   do not wait for other compilers at all
#
# Start it in the background and read the log files it names; a turn can take
# a long time to arrive when other sessions are building.
#
# A turn also waits for a compiler it did not start (an IDE, an older helper
# script). A compiler whose CPU time stands still is not compiling: it is a
# leftover of a build that ended, and waiting for it would hold every session
# up for good. After the time above the queue goes on and prints one line with
# the process id and start time. It never stops a process; ending the leftover
# is for a person. `status` lists every compiler with its start time and
# whether its CPU time moves.

set -u

BUILD_DIR="${BUILD_DIR:-build-rel}"
CONFIG="${CONFIG:-Release}"
STALE="${ALIEN_BUILD_QUEUE_STALE:-45}"   # seconds without a sign of life before a turn or a place in line is dropped
POLL="${ALIEN_BUILD_QUEUE_POLL:-2}"
IDLE="${ALIEN_BUILD_QUEUE_IDLE_COMPILER:-300}"
SAMPLE="${ALIEN_BUILD_QUEUE_COMPILER_SAMPLE:-30}"   # one reading starts PowerShell, about 2 s on this PC
COMPILERS="${ALIEN_BUILD_QUEUE_COMPILERS:-cl|link|MSBuild}"   # program names that count as a compiler; the self-test uses its own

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

compiler_pids() {   # the process id of every compiler on this PC, on one line
  tasklist //fo csv //nh 2>/dev/null | tr -d '\r"' |
    awk -F, -v re="^($(printf '%s' "$COMPILERS" | tr 'A-Z' 'a-z'))[.]exe$" 'tolower($1) ~ re { printf "%s ", $2 }'
}

compiler_readings() {   # per compiler: pid name cpu_milliseconds start_date start_time ("?" where Windows will not say)
  powershell -NoProfile -NonInteractive -Command "
    Get-Process -Name ${COMPILERS//|/,} -ErrorAction SilentlyContinue | ForEach-Object {
      \$cpu = '?'; \$start = '? ?'
      try { \$x = \$_.TotalProcessorTime; if (\$null -ne \$x) { \$cpu = [int64]\$x.TotalMilliseconds } } catch {}
      try { \$x = \$_.StartTime; if (\$null -ne \$x) { \$start = \$x.ToString('yyyy-MM-dd HH:mm:ss') } } catch {}
      '{0} {1}.exe {2} {3}' -f \$_.Id, \$_.ProcessName, \$cpu, \$start }
    exit 0" 2>/dev/null </dev/null   # exit 0: a name with no process is not a failure
}

# Reads every compiler's CPU time and compares it with the last reading kept in the queue folder.
# CPU time only ever grows, so an equal value means the process did no work in between, however
# long ago the last reading was. Prints per compiler: pid name start_date start_time how seconds
#   how = still (CPU time unchanged for that many seconds), moved, new (no earlier reading) or unknown
sample_compilers() {
  local out now pid name cpu d t rd rt rcpu rsince how since seen=" " f
  out=$(compiler_readings) || return 1
  now=$(date +%s)
  mkdir -p "$Q/compilers"
  while read -r pid name cpu d t; do
    [ -n "$pid" ] || continue
    seen="$seen$pid "
    rd=""; rt=""; rcpu=""; rsince=""
    [ -f "$Q/compilers/$pid" ] && read -r rd rt rcpu rsince < "$Q/compilers/$pid"
    if [ "$cpu" = "?" ]; then how=unknown; since=$now
    elif [ "$rd $rt" != "$d $t" ] || ! [ "$rsince" -gt 0 ] 2>/dev/null; then how=new; since=$now   # no reading yet, or the id now belongs to another process
    elif [ "$rcpu" != "$cpu" ]; then how=moved; since=$now
    else how=still; since=$rsince
    fi
    # Written under another name first, so a reader never finds half a reading.
    [ "$how" != still ] && printf '%s %s %s %s\n' "$d" "$t" "$cpu" "$since" > "$Q/compilers/.$pid.$$" && mv -f "$Q/compilers/.$pid.$$" "$Q/compilers/$pid"
    echo "$pid $name $d $t $how $((now - since))"
  done <<< "${out//$'\r'/}"
  for f in "$Q/compilers"/*; do   # readings of processes that have ended
    [ -e "$f" ] || continue
    case "$seen" in *" ${f##*/} "*) ;; *) rm -f "$f" ;; esac
  done
}

span() {   # seconds in words
  if [ "$1" -lt 120 ]; then echo "$1 s"
  elif [ "$1" -lt 7200 ]; then echo "$(($1 / 60)) min"
  else echo "$(($1 / 3600)) h $(($1 % 3600 / 60)) min"
  fi
}

describe() {   # one line of sample_compilers in words
  local cpu
  case "$5" in
    still) cpu="CPU time unchanged for $(span "$6")" ;;
    moved) cpu="CPU time moving" ;;
    new)   cpu="no earlier CPU time reading to compare with" ;;
    *)     cpu="CPU time cannot be read" ;;
  esac
  echo "$2 (process $1, started $3 $4): $cpu"
}

# A build started outside the queue (an older helper script, an IDE) still counts: wait for it.
# A compiler whose CPU time has stood still for $IDLE seconds is not one: say so and go on.
wait_for_compilers() {
  local quiet=0 began now=0 last=0 said=0 pids="" pid busy idle=" " sample="" words="" p name d t how secs
  began=$(date +%s)
  while [ $quiet -lt 3 ]; do
    pids=$(compiler_pids); busy=""
    if [ -n "$pids" ]; then
      now=$(date +%s)
      if [ $((now - last)) -ge "$SAMPLE" ]; then
        last=$now; idle=" "; words=""
        sample=$(sample_compilers)
        while read -r p name d t how secs; do
          [ -n "$p" ] || continue
          words="$words${words:+; }$(describe "$p" "$name" "$d" "$t" "$how" "$secs")"
          [ "$how" = still ] && [ "$IDLE" -gt 0 ] && [ "$secs" -ge "$IDLE" ] && idle="$idle$p "
        done <<< "$sample"
      fi
      for pid in $pids; do case "$idle" in *" $pid "*) ;; *) busy="$busy$pid " ;; esac; done
    fi
    if [ -n "$busy" ]; then
      quiet=0
      [ -f "$Q/lock/compiler-wait" ] || echo "since $(date -d "@$began" +%T)" > "$Q/lock/compiler-wait"   # for `status` and for the sessions in line
      if [ $((now - said)) -ge 60 ]; then
        said=$now
        echo "waiting for a compiler this turn did not start ($(span $((now - began)))): ${words:-process $busy(start time and CPU time could not be read)}"
      fi
    else
      quiet=$((quiet + 1))
    fi
    sleep 1
  done
  rm -f "$Q/lock/compiler-wait"
  while read -r p name d t how secs; do
    case " $pids" in *" $p "*) ;; *) continue ;; esac
    case "$idle" in *" $p "*) echo "not waiting for $(describe "$p" "$name" "$d" "$t" "$how" "$secs"), so it is not compiling. It looks like a leftover of an earlier build. Nothing was stopped: a person can end process $p in Task Manager." ;; esac
  done <<< "$sample"
}

take_turn() {   # $1 = what the turn is for
  local what=$1 first waited=0 held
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
    if [ $((waited % 60)) -lt "$POLL" ] && [ "$waited" -ge 60 ]; then
      held=""
      [ -f "$Q/lock/compiler-wait" ] && held="- it is waiting for a compiler it did not start, $(cat "$Q/lock/compiler-wait" 2>/dev/null) (tools/agent_build.sh status says which)"
      echo "waiting for a turn ($((waited / 60)) min): $(head -2 "$Q/lock/owner" 2>/dev/null | tr '\n' ' ')$held"
    fi
    sleep "$POLL"
  done
  [ -z "${ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK:-}" ] && wait_for_compilers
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

pinned_tag() {   # $1 = FetchContent name in capitals; prints its GIT_TAG in CMakeLists.txt
  tr -d '\r' < CMakeLists.txt | awk -v want="$1" '
    /FetchContent_Declare\(/ { n = $0; sub(/.*FetchContent_Declare\([ \t]*/, "", n); sub(/[ \t)].*/, "", n); on = (toupper(n) == want) }
    on { for (i = 1; i < NF; i++) if ($i == "GIT_TAG") { v = $(i + 1); sub(/\).*/, "", v); print v; exit } }'
}

# A shared folder overrides the pin in CMakeLists.txt, so one left behind by an upgrade would build the old
# version without a word. True when $deps/$2 is a checkout of what is pinned for $1; otherwise says why not.
at_pinned_version() {
  local dir="$deps/$2" pin head="" have="an unknown version (not a git checkout)"
  pin=$(pinned_tag "$1")
  # Without the .git test, git would answer for the repository the folder lies in.
  if [ -e "$dir/.git" ] && head=$(git -C "$dir" rev-parse -q --verify HEAD 2>/dev/null); then
    [ -n "$pin" ] && [ "$head" = "$(git -C "$dir" rev-parse -q --verify "$pin^{commit}" 2>/dev/null)" ] && return 0
    have=$(git -C "$dir" tag --points-at HEAD 2>/dev/null | head -1)
    have=${have:-commit ${head:0:12}}
  fi
  echo "skipped $2: has $have, CMakeLists.txt pins ${pin:-no GIT_TAG for it}; CMake will download the pinned version"
  return 1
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
    d=$(cd "$deps" 2>/dev/null && { pwd -W 2>/dev/null || pwd; })
    [ -n "$d" ] && echo "dependencies: $d" || echo "dependencies: none at $deps, CMake will download them"
    for pair in JUCE:juce-src CLAP:clap-src VST3SDK:vst3sdk-src ARASDK:arasdk-src ABLETONLINK:abletonlink-src; do
      name=${pair%%:*} folder=${pair#*:}
      if [ -d "$deps/$folder" ] && at_pinned_version "$name" "$folder"; then
        flags+=("-DFETCHCONTENT_SOURCE_DIR_$name=$d/$folder")
      else
        flags+=("-UFETCHCONTENT_SOURCE_DIR_$name")   # an earlier setup may have left it in the CMake cache
      fi
    done
    # MIDI 2.0: on when the package is there (tools/fetch_windows_midi_services.ps1 -Destination <deps>/wms).
    if [ -d "$deps/wms/Windows.Devices.Midi2.0.99.107-preview.15" ]; then
      flags+=("-DALIEN_WINDOWS_MIDI_SERVICES=ON" "-DALIEN_WINDOWS_MIDI_SERVICES_PACKAGE=$d/wms")
    else
      flags+=("-UALIEN_WINDOWS_MIDI_SERVICES")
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
      [ -f "$Q/lock/compiler-wait" ] && echo "  waiting for a compiler it did not start, $(cat "$Q/lock/compiler-wait" 2>/dev/null)"
    else
      echo "nobody has the turn"
    fi
    n=0
    for t in $(ls "$Q/tickets" 2>/dev/null | sort); do
      n=$((n + 1)); echo "waiting $n: $(tr '\n' ' ' < "$Q/tickets/$t")"
    done
    [ $n -eq 0 ] && echo "nobody is waiting"
    pids=$(compiler_pids)
    if [ -n "$pids" ]; then
      echo "compilers on this PC:"
      sample=$(sample_compilers)
      # With no earlier reading there is nothing to compare with yet: read once more.
      case "$sample" in *" new "*) sleep 3; sample=$(sample_compilers) ;; esac
      [ -n "$sample" ] || echo "  process $pids(start time and CPU time could not be read)"
      working=0   # 1 when some compiler is not past the limit: its idle parent (MSBuild) is then no leftover
      while read -r p name d t how secs; do
        [ -n "$p" ] || continue
        [ "$how" = still ] && [ "$secs" -ge "$IDLE" ] || working=1
      done <<< "$sample"
      while read -r p name d t how secs; do
        [ -n "$p" ] || continue
        note=""
        if [ "$how" = still ] && [ "$IDLE" -gt 0 ]; then
          if [ "$secs" -lt "$IDLE" ]; then note=" (the queue stops waiting for it at $(span "$IDLE"))"
          elif [ $working -eq 1 ]; then note=" - idle, but the queue still waits for the other compiler"
          else note=" - not compiling, a leftover: the queue does not wait for it"; fi
        fi
        echo "  $(describe "$p" "$name" "$d" "$t" "$how" "$secs")$note"
      done <<< "$sample"
    fi
    exit 0
    ;;

  *)
    sed -n '2,/^$/p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
