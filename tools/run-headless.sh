#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

mode="null"
scene="${OGRE_SCENE-title}"
exit_ms="${OGRE_EXIT_AFTER_MS-8000}"
timeout_sec="30"
rom="$root/assets/ogre64.z64"
keep_pref=0
log_path=""

usage() {
    cat <<'EOF'
Usage: tools/run-headless.sh [options] [-- extra args]

Options:
  --null             Run build-null/ogrebattle64 (default)
  --app              Run build-app/ogrebattle64
  --scene <scene>    Set OGRE_SCENE (default: title; pass "" to unset)
  --ms <exit_ms>     Set OGRE_EXIT_AFTER_MS (default: 8000)
  --timeout <sec>    Hard wall-clock timeout in seconds (default: 30)
  --rom <path>       ROM path (default: assets/ogre64.z64)
  --keep-pref        Keep temporary OGRE_PREF_DIR on exit
  --log <path>       Redirect stdout and stderr to <path>
  -h, --help         Show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --null) mode="null"; shift ;;
        --app) mode="app"; shift ;;
        --scene)
            [ $# -ge 2 ] || { echo "run-headless.sh: --scene requires an argument" >&2; exit 2; }
            scene="$2"; shift 2 ;;
        --ms)
            [ $# -ge 2 ] || { echo "run-headless.sh: --ms requires an argument" >&2; exit 2; }
            exit_ms="$2"; shift 2 ;;
        --timeout)
            [ $# -ge 2 ] || { echo "run-headless.sh: --timeout requires an argument" >&2; exit 2; }
            timeout_sec="$2"; shift 2 ;;
        --rom)
            [ $# -ge 2 ] || { echo "run-headless.sh: --rom requires an argument" >&2; exit 2; }
            rom="$2"; shift 2 ;;
        --keep-pref) keep_pref=1; shift ;;
        --log)
            [ $# -ge 2 ] || { echo "run-headless.sh: --log requires an argument" >&2; exit 2; }
            log_path="$2"; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        --) shift; break ;;
        -*) echo "run-headless.sh: unknown option $1" >&2; usage >&2; exit 2 ;;
        *) break ;;
    esac
done

if [ "$mode" = "app" ]; then
    bin="$root/build-app/ogrebattle64"
else
    bin="$root/build-null/ogrebattle64"
fi

if [ ! -x "$bin" ]; then
    echo "run-headless.sh: executable not found: $bin" >&2
    exit 1
fi

if [ ! -f "$rom" ]; then
    echo "run-headless.sh: ROM not found: $rom" >&2
    exit 1
fi

created_pref=""
cleanup() {
    if [ -n "$created_pref" ] && [ "$keep_pref" -eq 0 ]; then
        rm -rf "$created_pref"
    fi
}
trap cleanup EXIT INT TERM

if [ -z "${OGRE_PREF_DIR:-}" ]; then
    created_pref="$(mktemp -d "${TMPDIR:-/tmp}/ogre-headless.XXXXXX")"
    export OGRE_PREF_DIR="$created_pref"
fi

export OGRE_NO_AUDIO=1
export OGRE_MOD_TEST=1

if [ -n "$scene" ]; then
    export OGRE_SCENE="$scene"
else
    unset OGRE_SCENE || true
fi

if [ -n "$exit_ms" ]; then
    export OGRE_EXIT_AFTER_MS="$exit_ms"
else
    unset OGRE_EXIT_AFTER_MS || true
fi

run_with_timeout() {
    python3 - "$timeout_sec" "$bin" "$rom" "$@" <<'PY'
import os
import signal
import subprocess
import sys

timeout = float(sys.argv[1])
cmd = sys.argv[2:]

proc = subprocess.Popen(cmd, start_new_session=True)

def terminate_group():
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        proc.wait(timeout=2.0)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait()

def handle_signal(signum, _frame):
    terminate_group()
    sys.exit(128 + signum)

signal.signal(signal.SIGINT, handle_signal)
signal.signal(signal.SIGTERM, handle_signal)

try:
    rc = proc.wait(timeout=timeout)
    sys.exit(rc)
except subprocess.TimeoutExpired:
    terminate_group()
    sys.stderr.write(f"run-headless.sh: timed out after {timeout:g}s\n")
    sys.exit(124)
PY
}

set +e
if [ -n "$log_path" ]; then
    mkdir -p "$(dirname "$log_path")"
    run_with_timeout "$@" >"$log_path" 2>&1
    rc=$?
else
    run_with_timeout "$@"
    rc=$?
fi
set -e

if [ -n "$created_pref" ] && [ "$keep_pref" -eq 1 ]; then
    echo "run-headless.sh: kept OGRE_PREF_DIR=$created_pref" >&2
fi

exit "$rc"
