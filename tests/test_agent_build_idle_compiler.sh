#!/bin/bash
# Self-test for the leftover-compiler rule of tools/agent_build.sh.
#
# Run from Git Bash, anywhere inside the repository:  bash tests/test_agent_build_idle_compiler.sh
# It takes three to six minutes, longer while the PC is busy. It uses its own queue folder and
# two harmless stand-in programs (copies of cmd.exe under names only this test uses), so real
# builds and the real queue are not touched, and it needs no compiler. Exit code 0 means every
# check passed. KEEP=1 keeps the log files and prints their folder.

set -u
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
failed=0
idle_win="" busy_win="" queue_pid=""

export ALIEN_BUILD_QUEUE="$work/q"
export ALIEN_BUILD_QUEUE_COMPILERS="agentbuildidle|agentbuildbusy"
export ALIEN_BUILD_QUEUE_IDLE_COMPILER=20
export ALIEN_BUILD_QUEUE_COMPILER_SAMPLE=5

cleanup() {
  [ -n "$queue_pid" ] && kill "$queue_pid" 2>/dev/null
  for p in $idle_win $busy_win; do taskkill //pid "$p" //t //f > /dev/null 2>&1; done
  if [ -n "${KEEP:-}" ]; then echo "logs kept in $work"; else rm -rf "$work"; fi
}
trap cleanup EXIT

check() {   # $1 = what is checked; the rest is the test
  local what=$1; shift
  if "$@"; then echo "ok    $what"; else echo "FAIL  $what"; failed=1; fi
}
has() { grep -qE "$2" "$1"; }
hasnt() { ! grep -qE "$2" "$1"; }
alive() { tasklist //fi "PID eq $1" //fo csv //nh 2>/dev/null | grep -q "\"$1\""; }
win_pid() { tasklist //fi "IMAGENAME eq $1" //fo csv //nh 2>/dev/null | tr -d '\r"' | awk -F, -v n="$1" '$1 == n { print $2; exit }'; }
finished() { ! kill -0 "$1" 2>/dev/null; }
status_has() { tools/agent_build.sh status > "$work/status.log" 2>&1; has "$work/status.log" "$1"; }
wait_until() {   # $1 = seconds, the rest = a test that must become true in that time
  local end=$(( $(date +%s) + $1 )); shift
  while [ "$(date +%s)" -lt "$end" ]; do "$@" && return 0; sleep 1; done
  return 1
}

cd "$root" || exit 2
cp "$COMSPEC" "$work/agentbuildidle.exe" && cp "$COMSPEC" "$work/agentbuildbusy.exe" || { echo "cannot copy cmd.exe"; exit 2; }

# A compiler that does nothing: it sits waiting for a child that sleeps, so its CPU time stands still.
"$work/agentbuildidle.exe" //c "ping -n 1800 127.0.0.1 >nul" &
# A compiler that works: a short burst of counting, then a one second pause, over and over.
"$work/agentbuildbusy.exe" //c "for /l %i in (1,1,1800) do @(for /l %j in (1,1,30000) do @set x=%j) & ping -n 2 127.0.0.1 >nul" &
sleep 3
idle_win=$(win_pid agentbuildidle.exe); busy_win=$(win_pid agentbuildbusy.exe)
check "the two stand-in compilers run" eval '[ -n "$idle_win" ] && [ -n "$busy_win" ] && alive "$idle_win" && alive "$busy_win"'
idle_line="agentbuildidle.exe \(process $idle_win, started [0-9-]+ [0-9:]+\): CPU time unchanged for [0-9]+ (s|min)"
busy_line="agentbuildbusy.exe \(process $busy_win, started [0-9-]+ [0-9:]+\): CPU time (moving|unchanged for [0-9] s)"

# 1. A turn waits while a compiler works, even when the idle one is past the limit.
tools/agent_build.sh run -- echo built-1 > "$work/one.log" 2>&1 &
queue_pid=$!
# The holder says that it waits only after its first reading, which can take a while on a busy PC.
holder_waits() { status_has "$idle_line - idle, but the queue still waits for the other compiler" && has "$work/status.log" "waiting for a compiler it did not start, since [0-9:]+"; }
check "status shows the holder waiting and the idle compiler past the limit, with its start time" wait_until 240 holder_waits
check "status shows the working compiler" has "$work/status.log" "$busy_line"
sleep 20
check "the working compiler is still waited for" eval '! finished "$queue_pid" && hasnt "$work/one.log" "built-1"'
check "the waiting session names the compilers it sees" has "$work/one.log" "^waiting for a compiler this turn did not start .*agentbuildbusy.exe \(process $busy_win, started "
check "nothing is said about a leftover while a compiler works" hasnt "$work/one.log" "not waiting for"

# 2. When the working compiler ends, the turn goes on past the idle one and says so, without stopping it.
taskkill //pid "$busy_win" //t //f > /dev/null 2>&1; busy_win=""
check "the turn goes on once only the idle compiler is left" wait_until 120 finished "$queue_pid"
check "the command of the turn ran" has "$work/one.log" "^built-1"
check "one line names the idle compiler's process id and start time" has "$work/one.log" "^not waiting for $idle_line, so it is not compiling"
check "the idle compiler was not stopped" alive "$idle_win"
check "the turn was given back" eval '[ ! -e "$ALIEN_BUILD_QUEUE/lock" ]'

check "status calls the idle compiler a leftover once nothing else works" status_has "$idle_line - not compiling, a leftover"

# 3. The next turn does not start the clock again: the reading is kept in the queue folder.
before=$(cat "$ALIEN_BUILD_QUEUE/compilers/$idle_win" 2>/dev/null)
tools/agent_build.sh run -- echo built-2 > "$work/two.log" 2>&1
check "a later turn runs past the idle compiler" has "$work/two.log" "^built-2"
check "a later turn names it again" has "$work/two.log" "^not waiting for agentbuildidle.exe \(process $idle_win,"
check "a later turn keeps the first reading" eval '[ -n "$before" ] && [ "$before" = "$(cat "$ALIEN_BUILD_QUEUE/compilers/$idle_win" 2>/dev/null)" ]'

# 4. With the limit set to 0 the idle compiler is waited for, as before this rule existed.
ALIEN_BUILD_QUEUE_IDLE_COMPILER=0 tools/agent_build.sh run -- echo built-3 > "$work/three.log" 2>&1 &
queue_pid=$!
check "limit 0: the turn sees the idle compiler" wait_until 120 has "$work/three.log" "^waiting for a compiler this turn did not start .*$idle_line"
sleep 30
check "limit 0: the idle compiler is still waited for" eval '! finished "$queue_pid" && hasnt "$work/three.log" "built-3|not waiting for"'
kill "$queue_pid" 2>/dev/null; wait "$queue_pid" 2>/dev/null; queue_pid=""
check "a stopped wait gives the turn back" eval '[ ! -e "$ALIEN_BUILD_QUEUE/lock" ]'

# 5. ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK skips the wait altogether.
ALIEN_BUILD_QUEUE_IDLE_COMPILER=0 ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK=1 tools/agent_build.sh run -- echo built-4 > "$work/four.log" 2>&1
check "no compiler check: the turn runs at once" has "$work/four.log" "^built-4"
check "no compiler check: nothing is said about compilers" hasnt "$work/four.log" "compiler"

if [ $failed -eq 0 ]; then echo "all checks passed"; else echo "some checks failed; logs:"; tail -n 20 "$work"/*.log; fi
exit $failed
