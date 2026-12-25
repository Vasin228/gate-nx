#!/bin/sh
# Optional single-process synthetic suite, separate from platform/check.sh.
set -eu
mode=${1:-host}
case "$mode" in
    host|sanitize|link) ;;
    *) printf 'usage: sh platform/combined/check.sh {host|sanitize|link}\n' >&2; exit 2 ;;
esac
root=$(CDPATH= cd -P "$(dirname "$0")/.." && pwd)
out=${OUT_DIR:-"$root/../build/combined-$mode"}
mkdir -p "$(dirname "$out")"
if ! mkdir "$out"; then
    printf 'Choose a new OUT_DIR for this run: %s\n' "$out" >&2
    exit 1
fi

if [ "$mode" = link ]; then
    : "${DEVKITPRO:?set DEVKITPRO to a devkitPro installation containing libnx}"
    nx="$DEVKITPRO/libnx"
    bin="${DEVKITA64:-"$DEVKITPRO/devkitA64"}/bin"
    cc="$bin/aarch64-none-elf-gcc"
    nm="$bin/aarch64-none-elf-nm"
    set -- -march=armv8-a -mtune=cortex-a57 -mno-outline-atomics -mtp=soft -fPIE \
        -D__SWITCH__ -O2 -ffunction-sections -fdata-sections "-I$nx/include"
else
    cc=${CC:-cc}
    # The unchanged parts fixture has bounded waits but not a timed join.
    # Refuse an unbounded host execution if GNU timeout is unavailable.
    if ! command -v timeout >/dev/null 2>&1 || ! timeout --version 2>/dev/null | grep -q 'GNU coreutils'; then
        printf 'combined host test requires GNU coreutils timeout\n' >&2
        exit 2
    fi
    if [ "$mode" = sanitize ]; then
        set -- -pthread -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
    else
        set -- -pthread -O2
    fi
fi

compile() {
    input=$1 object=$2
    shift 2
    "$cc" -std=c11 -Wall -Wextra -Werror "$@" \
        "-I$root/input" "-I$root/audio" "-I$root/save" "-I$root/app" \
        "-I$root/perf" "-I$root/budget" "-I$root/diag_journal" \
        "-I$root/parts" "-I$root/dispatch" -c "$input" -o "$object"
}
for core in input audio save app perf budget diag_journal parts dispatch; do
    compile "$root/$core/gx_$core.c" "$out/gx_$core.o" "$@"
done
# Rename only the entry symbols of these unchanged fixtures, not the cores.
compile "$root/smoke/qa_smoke.c" "$out/qa_smoke.o" "$@" -Dmain=gx_combined_smoke_main
compile "$root/dispatch/qa_parts_dispatch.c" "$out/qa_parts_dispatch.o" "$@" -Dmain=gx_combined_parts_main
compile "$root/combined/qa_combined.c" "$out/qa_combined.o" "$@"

if [ "$mode" = link ]; then
    elf="$out/combined-link-only.elf"
    "$cc" -march=armv8-a -mtune=cortex-a57 -mno-outline-atomics -mtp=soft -fPIE \
        "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
        "$out/gx_input.o" "$out/gx_audio.o" "$out/gx_save.o" "$out/gx_app.o" \
        "$out/gx_perf.o" "$out/gx_budget.o" "$out/gx_diag_journal.o" \
        "$out/gx_parts.o" "$out/gx_dispatch.o" "$out/qa_smoke.o" \
        "$out/qa_parts_dispatch.o" "$out/qa_combined.o" "-L$nx/lib" -lnx -o "$elf"
    unresolved=$("$nm" -u "$elf")
    if [ -n "$unresolved" ]; then
        printf 'combined: unexpected undefined symbols:\n%s\n' "$unresolved" >&2
        exit 1
    fi
    printf 'combined: native link passed (synthetic QA, not executed)\n'
    exit 0
fi

exe="$out/qa_combined"
"$cc" "$@" \
    "$out/gx_input.o" "$out/gx_audio.o" "$out/gx_save.o" "$out/gx_app.o" \
    "$out/gx_perf.o" "$out/gx_budget.o" "$out/gx_diag_journal.o" \
    "$out/gx_parts.o" "$out/gx_dispatch.o" "$out/qa_smoke.o" \
    "$out/qa_parts_dispatch.o" "$out/qa_combined.o" -o "$exe"
log="$out/combined.log"
err="$out/combined.err"
status=0
timeout --kill-after=5s 150s "$exe" >"$log" 2>"$err" || status=$?
cat "$log"
if [ -s "$err" ]; then cat "$err" >&2; fi
if [ "$status" -ne 0 ]; then
    printf 'combined: process failed or timed out (exit %s); no aggregate success\n' "$status" >&2
    exit "$status"
fi
summary='COMBINED PASS smoke=PASS parts_dispatch=PASS scenarios=2/2 (synthetic only)'
smoke='PASS consolidated own smoke 3/3 scenarios; 16916 checks; logical budget and invented ticks ONLY; NOT game/GPU/FPS.'
parts='PASS owned synthetic parts+dispatch submitted=1037 collected=1037 exact=1027 short=1 io=4 cancelled=5 callback=1033 stage_refusals=6 opens=12 closes=12'
if [ -s "$err" ] || [ "$(tail -n 1 "$log")" != "$summary" ] ||
   [ "$(grep -c '^COMBINED ' "$log")" -ne 1 ] ||
   [ "$(grep -Fxc "$smoke" "$log")" -ne 1 ] ||
   [ "$(grep -Fxc "$parts" "$log")" -ne 1 ]; then
    printf 'combined: incomplete or unexpected summary; no aggregate success\n' >&2
    exit 1
fi
