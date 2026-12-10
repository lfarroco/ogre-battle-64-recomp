#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

failures=0
results=()

record_pass() {
    results+=("PASS  $1")
}

record_fail() {
    results+=("FAIL  $1")
    failures=$((failures + 1))
}

run_make_check() {
    local name="$1"
    local target="$2"
    local out
    if out="$(make --no-print-directory "$target" 2>&1)"; then
        record_pass "$name"
    else
        record_fail "$name"
        printf '%s\n' "$out" >&2
    fi
}

check_probe_tags() {
    local tracked_hits=""
    local gen_hits=""
    local gen_dirs=()
    local d

    tracked_hits="$(git grep -nE 'probe[0-9]{2,3}' -- app/ config/ tools/ mods/ ':!tools/preflight.sh' || true)"

    shopt -s nullglob
    for d in RecompiledFuncs Bank*Funcs; do
        if [ -d "$d" ]; then
            gen_dirs+=("$d")
        fi
    done
    shopt -u nullglob

    if [ ${#gen_dirs[@]} -gt 0 ]; then
        gen_hits="$(grep -rlE 'probe[0-9]{2,3}' "${gen_dirs[@]}" || true)"
    fi

    if [ -z "$tracked_hits" ] && [ -z "$gen_hits" ]; then
        record_pass "probe-tags"
    else
        record_fail "probe-tags"
        if [ -n "$tracked_hits" ]; then
            printf 'tracked probe tags found:\n%s\n' "$tracked_hits" >&2
        fi
        if [ -n "$gen_hits" ]; then
            printf 'generated probe tags found:\n%s\n' "$gen_hits" >&2
        fi
    fi
}

check_staged_paths() {
    local bad=()
    local path

    while IFS= read -r path; do
        [ -n "$path" ] || continue
        case "$path" in
            *.z64|*.n64|*.v64)
                bad+=("ROM: $path")
                ;;
            tools/RT64|tools/RT64/*|tools/N64ModernRuntime|tools/N64ModernRuntime/*|tools/N64Recomp|tools/N64Recomp/*|tools/RecompFrontend|tools/RecompFrontend/*)
                bad+=("submodule: $path")
                ;;
        esac
    done < <(git diff --cached --name-only)

    if [ ${#bad[@]} -eq 0 ]; then
        record_pass "staged-paths"
    else
        record_fail "staged-paths"
        printf 'disallowed staged paths:\n' >&2
        printf '  %s\n' "${bad[@]}" >&2
    fi
}

run_make_check "docs-check" "docs-check"
run_make_check "patch-check" "patch-check"
run_make_check "cross-bank-check" "cross-bank-check"
run_make_check "stub-check" "stub-check"
check_probe_tags
check_staged_paths

printf '%s\n' "${results[@]}"

if [ "$failures" -ne 0 ]; then
    echo "preflight: $failures check(s) failed" >&2
    exit 1
fi

echo "preflight: all ${#results[@]} checks passed"
