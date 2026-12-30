#!/usr/bin/env bash
# smoke test for the command line. needs no display and no systemd
# usage: cli_smoke.sh <path to archvital> [expected version]
set -u
BIN=$1
VERSION=${2:-}
unset DISPLAY WAYLAND_DISPLAY NO_COLOR
export LC_ALL=C.UTF-8

TMP=$(mktemp -d)
PIDS=()
cleanup() {
    for p in "${PIDS[@]}"; do kill "$p" 2>/dev/null; done
    rm -rf "$TMP"
}
trap cleanup EXIT

fails=0
fail() { echo "FAIL: $*"; fails=$((fails + 1)); }

# run <expected exit code> <args...>, output lands in $OUT and $ERR
run() {
    local want=$1; shift
    "$BIN" "$@" >"$TMP/out" 2>"$TMP/err" </dev/null
    local got=$?
    OUT=$(cat "$TMP/out"); ERR=$(cat "$TMP/err")
    [ "$got" = "$want" ] || fail "'$*' exited $got, expected $want: $ERR"
}
has() { case $OUT in *"$1"*) ;; *) fail "output of $2 lacks '$1'";; esac; }

run 0 --version;            has "archvital $VERSION" --version
run 0 -V
run 0 version --json;       has '"schema":1' "version --json"
run 0 --help;               has "processes" --help
run 0 -h
run 0 help kill;            has "pid[:ticks]" "help kill"
run 0 ps --help;            has "--tree" "ps --help"

run 2 bogus
run 2 --bogus
run 2 cpu --bogus
run 2 cpu extra
run 2 mem -r
run 2 ps -s nope
run 2 ps -n
run 2 --interval 1 cpu
run 2 --color sometimes mem
run 2 help bogus

for c in overview cpu mem gpu disk net connections processes; do
    run 0 "$c" --interval 50
    run 0 --json "$c" --interval 50
    has '"schema":1' "$c --json"
    has "\"command\":\"$c\"" "$c --json"
done
run 0 --json;               has '"command":"overview"' "--json alone"
run 0 connections -l -f 127 --proto tcp
run 0 ps -s mem -r -n 5 -k -t --interval 50
run 0 ps -n 3 --interval 50
[ "$(wc -l <"$TMP/out")" = 4 ] || fail "ps -n 3 should print a header and 3 rows"
run 0 ps -u "$(id -u)" --interval 50

# diagnostics depends on the machine, only the shape is checked
"$BIN" diag --json --interval 50 >"$TMP/out" 2>&1; code=$?
[ $code -le 1 ] || fail "diag exited $code"
OUT=$(cat "$TMP/out");      has '"findings"' "diag --json"

run 0 top -n 2 -d 0.1 --interval 50
case $OUT in *$'\033'*) fail "top without a terminal printed escape codes";; esac
run 0 top --interval 50;    has "Name" "top single frame"
run 0 --json top -n 2 -d 0.1 --interval 50
[ "$(wc -l <"$TMP/out")" = 2 ] || fail "top --json -n 2 should print two lines"

# colour
run 0 help
NO_COLOR=1 "$BIN" mem >"$TMP/out"; grep -q $'\033' "$TMP/out" && fail "NO_COLOR output has escapes"
run 0 --color always mem;   has $'\033[' "--color always"
run 0 --no-color mem
case $OUT in *$'\033'*) fail "--no-color output has escapes";; esac

# a closed pipe is not an error message
"$BIN" ps -k --interval 50 2>"$TMP/err" | head -n 1 >/dev/null
[ -s "$TMP/err" ] && fail "ps | head wrote to stderr: $(cat "$TMP/err")"

# process details and kill, only on processes started here
sleep 30 & target=$!; PIDS+=("$target")
run 0 process "$target" --interval 50
identity=$(sed -n 's/^Identity: *//p' "$TMP/out")
case $identity in "$target":[0-9]*) ;; *) fail "no identity for $target: '$identity'";; esac
run 0 --json info "$target" --interval 50; has "\"identity\":\"$identity\"" "info --json"
run 3 kill "$target:1"
kill -0 "$target" 2>/dev/null || fail "identity mismatch still signalled the process"
run 2 kill 0
run 2 kill -- -1
run 2 kill "$target" abc
run 2 kill -s NOPE "$target"
kill -0 "$target" 2>/dev/null || fail "a usage error still signalled the process"
run 0 kill -s KILL "$identity"
wait "$target" 2>/dev/null
kill -0 "$target" 2>/dev/null && fail "kill left the process running"
run 3 kill "$target"
run 3 process 999999999

# zombies stay visible without -k
bash -c 'sleep 0.1 & exec sleep 20' & parent=$!; PIDS+=("$parent")
sleep 0.5
run 0 ps --json --interval 50
grep -q "\"ppid\":$parent,[^}]*\"state\":\"Z\"" "$TMP/out" || fail "zombie child is missing from ps"

# control characters in a process name never reach the terminal
evil="$TMP/$(printf 'ev\033il')"
cp "$(command -v sleep)" "$evil"
"$evil" 20 & bad=$!; PIDS+=("$bad")
sleep 0.2
run 0 ps -f "$bad" --interval 50; has "ev?il" "ps with an escape in a name"
case $OUT in *$'\033'*) fail "escape from a process name reached the output";; esac

if [ $fails -ne 0 ]; then echo "$fails check(s) failed"; exit 1; fi
echo "cli smoke test passed"
