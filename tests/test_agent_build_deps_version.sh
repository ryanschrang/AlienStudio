#!/bin/bash
# Self-test for the shared dependency version check of `tools/agent_build.sh setup`.
#
# Run from Git Bash, anywhere inside the repository:  bash tests/test_agent_build_deps_version.sh
# It takes under a minute. It works in a throwaway repository with throwaway dependency folders and
# a stand-in cmake that only records its arguments, so nothing is downloaded or built and the real
# queue and the real build-deps folder are not touched. Exit code 0 means every check passed.
# KEEP=1 keeps the files and prints their folder.

set -u
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
failed=0

cleanup() { if [ -n "${KEEP:-}" ]; then echo "files kept in $work"; else rm -rf "$work"; fi; }
trap cleanup EXIT

check() {   # $1 = what is checked; the rest is the test
  local what=$1; shift
  if "$@"; then echo "ok    $what"; else echo "FAIL  $what"; failed=1; fi
}
has() { grep -qE -- "$2" "$1"; }
hasnt() { ! grep -qE -- "$2" "$1"; }

mkdir -p "$work/bin"
cat > "$work/bin/cmake" <<'EOF'
#!/bin/bash
[ "$1" = "--build" ] || printf '%s\n' "$@" > "$CMAKE_ARGS"
EOF
chmod +x "$work/bin/cmake"

repo="$work/repo"
git init -q "$repo"
cat > "$repo/CMakeLists.txt" <<'EOF'
FetchContent_Declare(JUCE GIT_REPOSITORY https://example.invalid/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
FetchContent_Declare(Clap GIT_REPOSITORY https://example.invalid/clap.git GIT_TAG 1.2.7 GIT_SHALLOW TRUE)
    FetchContent_Declare(AraSdk GIT_REPOSITORY https://example.invalid/ARA_SDK.git GIT_TAG releases/2.3.0 GIT_SHALLOW TRUE
        GIT_SUBMODULES ARA_API)
FetchContent_Declare(AbletonLink GIT_REPOSITORY https://example.invalid/link.git
    GIT_TAG Link-4.1.1 GIT_SHALLOW TRUE)
            FetchContent_Declare(Vst3Sdk GIT_REPOSITORY https://example.invalid/vst3sdk.git GIT_TAG v3.8.0_build_66)
EOF
# Real checkouts have CRLF line ends on Windows.
sed -i 's/$/\r/' "$repo/CMakeLists.txt"

deps="$repo/build-deps"   # inside the repository, as beside the real main checkout

checkout() {   # $1 = folder name, $2 = tag: a one-commit checkout of that version
  rm -rf "${deps:?}/$1"
  git init -q "$deps/$1"
  git -C "$deps/$1" -c user.name=t -c user.email=t@example.invalid commit -q --allow-empty -m v
  git -C "$deps/$1" tag "$2"
}

all_pinned() {
  checkout juce-src 9.0.7
  checkout clap-src 1.2.7
  checkout vst3sdk-src v3.8.0_build_66
  checkout arasdk-src releases/2.3.0
  checkout abletonlink-src Link-4.1.1
}

setup() {   # $1 = log name
  ( cd "$repo" && PATH="$work/bin:$PATH" CMAKE_ARGS="$work/$1.args" ALIEN_DEPS="$deps" ALIEN_BUILD_QUEUE="$work/q" \
    ALIEN_BUILD_QUEUE_NO_COMPILER_CHECK=1 BUILD_DIR="$work/build" bash "$root/tools/agent_build.sh" setup ) > "$work/$1.log" 2>&1
}

used() { has "$work/$1.args" "^-DFETCHCONTENT_SOURCE_DIR_$2=.*/$3\$"; }
# Not passed, and any value an earlier setup left in the CMake cache is removed.
dropped() { hasnt "$work/$1.args" "^-DFETCHCONTENT_SOURCE_DIR_$2=" && has "$work/$1.args" "^-UFETCHCONTENT_SOURCE_DIR_$2\$"; }

# 1. Every folder at its pinned version: all five are used.
all_pinned
check "matching folders: setup succeeds" setup match
for pair in JUCE:juce-src CLAP:clap-src VST3SDK:vst3sdk-src ARASDK:arasdk-src ABLETONLINK:abletonlink-src; do
  check "matching folders: ${pair#*:} is used" used match "${pair%%:*}" "${pair#*:}"
done
check "matching folders: nothing is reported" hasnt "$work/match.log" "skipped"

# 2. One folder left behind by an upgrade: reported with both versions and not used.
checkout juce-src 8.0.10
check "stale folder: setup succeeds" setup stale
check "stale folder: the report names it and both versions" has "$work/stale.log" "^skipped juce-src: has 8\.0\.10, CMakeLists\.txt pins 9\.0\.7"
check "stale folder: it is not used" dropped stale JUCE
check "stale folder: the others are still used" used stale CLAP clap-src

# 3. A folder that is not a git checkout has no version to compare, even inside another repository.
all_pinned
rm -rf "$deps/clap-src/.git"
check "no checkout: setup succeeds" setup nogit
check "no checkout: it is reported" has "$work/nogit.log" "^skipped clap-src: has an unknown version.*pins 1\.2\.7"
check "no checkout: it is not used" dropped nogit CLAP

# 4. A folder that is missing is left to CMake, and does not hold back the others.
all_pinned
rm -rf "$deps/juce-src"
check "missing folder: setup succeeds" setup missing
check "missing folder: it is not used" dropped missing JUCE
check "missing folder: the others are still used" used missing CLAP clap-src

# 5. The real CMakeLists.txt: a pin is found for every shared folder.
cp "$root/CMakeLists.txt" "$repo/CMakeLists.txt"
for name in juce-src clap-src vst3sdk-src arasdk-src abletonlink-src; do checkout "$name" not-a-release; done
check "real pins: setup succeeds" setup real
for name in juce-src clap-src vst3sdk-src arasdk-src abletonlink-src; do
  check "real pins: found for $name" has "$work/real.log" "^skipped $name: has not-a-release, CMakeLists\.txt pins [A-Za-z0-9./_-]*[0-9][A-Za-z0-9./_-]*;"
done

if [ $failed -eq 0 ]; then echo "all checks passed"; else echo "some checks failed; logs:"; tail -n 20 "$work"/*.log; fi
exit $failed
