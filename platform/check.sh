#!/bin/sh
# Run from any directory. Builds only project-authored adapter fixtures.
set -eu
mode=${1:-host}
case "$mode" in
    host|sanitize|link) ;;
    *) printf 'usage: sh platform/check.sh {host|sanitize|link}\n' >&2; exit 2 ;;
esac
root=$(CDPATH= cd -P "$(dirname "$0")" && pwd)
out=${OUT_DIR:-"$root/../build/platform-$mode"}
mkdir -p "$(dirname "$out")"
# Do not mix outputs from different compilers or reuse a previous result.
if ! mkdir "$out"; then
    printf 'Choose a new OUT_DIR for this run: %s\n' "$out" >&2
    exit 1
fi

if [ "$mode" = link ]; then
    : "${DEVKITPRO:?set DEVKITPRO to a devkitPro installation containing libnx}"
    nx="$DEVKITPRO/libnx"
    bin="${DEVKITA64:-"$DEVKITPRO/devkitA64"}/bin"
    cc="$bin/aarch64-none-elf-gcc"
    ar="$bin/aarch64-none-elf-ar"
    nm="$bin/aarch64-none-elf-nm"
    set -- -march=armv8-a -mtune=cortex-a57 -mno-outline-atomics -mtp=soft -fPIE
else
    cc=${CC:-cc}
    if [ "$mode" = sanitize ]; then
        set -- -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
    else
        set -- -O2
    fi
fi

for module in input audio save app perf parts budget diag_journal dispatch session_reader sr_file boot; do
    src="$root/$module"
    if [ "$mode" != link ]; then
        exe="$out/qa_$module"
        if [ "$module" = app ]; then
            "$cc" -std=c11 -Wall -Wextra -Werror "$@" \
                "-I$root/input" "-I$root/audio" "-I$root/save" \
                "$src/gx_app.c" "$src/qa_app.c" \
                "$root/input/gx_input.c" "$root/audio/gx_audio.c" \
                "$root/save/gx_save.c" -o "$exe"
        elif [ "$module" = sr_file ]; then
            "$cc" -std=c11 -Wall -Wextra -Werror -pthread "$@" \
                "-I$root/session_reader" "$root/session_reader/gx_session_reader.c" \
                "$src/gx_sr_file.c" "$src/qa_sr_file.c" -o "$exe"
        elif [ "$module" = parts ] || [ "$module" = diag_journal ] || [ "$module" = dispatch ] || [ "$module" = session_reader ]; then
            "$cc" -std=c11 -Wall -Wextra -Werror -pthread "$@" \
                "$src/gx_$module.c" "$src/qa_$module.c" -o "$exe"
        else
            "$cc" -std=c11 -Wall -Wextra -Werror "$@" \
                "$src/gx_$module.c" "$src/qa_$module.c" -o "$exe"
        fi
        "$exe"
        continue
    fi

    # Pure budget core: no native provider or private freestanding helper.
    if [ "$module" = budget ]; then
        for stem in gx_budget qa_budget; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_budget.a"
        "$ar" rcsD "$lib" "$out/gx_budget.o"
        elf="$out/budget-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_budget.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (synthetic QA, not executed)\n' "$module"
        continue
    fi

    # Diagnostic journal: same portable pthread fixture; no native provider.
    if [ "$module" = diag_journal ]; then
        for stem in gx_diag_journal qa_diag_journal; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -D__SWITCH__ "-I$nx/include" \
                -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_diag_journal.a"
        "$ar" rcsD "$lib" "$out/gx_diag_journal.o"
        elf="$out/diag_journal-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_diag_journal.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (synthetic QA, not executed)\n' "$module"
        continue
    fi

    # Owner dispatch: one portable pthread identity/atomic core and inert target QA.
    if [ "$module" = dispatch ]; then
        for stem in gx_dispatch qa_dispatch_native; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -D__SWITCH__ "-I$nx/include" \
                -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_owner_dispatch.a"
        "$ar" rcsD "$lib" "$out/gx_dispatch.o"
        elf="$out/dispatch-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_dispatch_native.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (not executed)\n' "$module"
        continue
    fi

    # Session reader: pure logical-loan core; synthetic pthread QA link-only.
    if [ "$module" = session_reader ]; then
        for stem in gx_session_reader qa_session_reader; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -D__SWITCH__ "-I$nx/include" \
                -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_session_reader.a"
        "$ar" rcsD "$lib" "$out/gx_session_reader.o"
        elf="$out/session-reader-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_session_reader.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (synthetic QA, not executed)\n' "$module"
        continue
    fi

    # Borrowed read-only file adapter: fake portable QA + separate inert native references.
    if [ "$module" = sr_file ]; then
        for stem in gx_sr_file gx_sr_file_nx qa_sr_file qa_sr_file_nx; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -D__SWITCH__ "-I$nx/include" "-I$root/session_reader" \
                -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_sr_file.a"
        "$ar" rcsD "$lib" "$out/gx_sr_file.o" "$out/gx_sr_file_nx.o"
        elf="$out/sr-file-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_sr_file.o" "$lib" "$out/libgx_session_reader.a" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        elf="$out/sr-file-nx-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_sr_file_nx.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s native API: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (synthetic QA and inert typed API references, not executed)\n' "$module"
        continue
    fi

    # Boot/session transaction: portable synthetic callback QA, no native provider.
    if [ "$module" = boot ]; then
        for stem in gx_boot qa_boot; do
            "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
                -fdata-sections -D__SWITCH__ "-I$nx/include" \
                -c "$src/$stem.c" -o "$out/$stem.o"
        done
        lib="$out/libgx_boot.a"
        "$ar" rcsD "$lib" "$out/gx_boot.o"
        elf="$out/boot-link-only.elf"
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_boot.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
        unresolved=$("$nm" -u "$elf")
        if [ -n "$unresolved" ]; then
            printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
            exit 1
        fi
        printf '%s: native link passed (synthetic QA, not executed)\n' "$module"
        continue
    fi

    for stem in "gx_$module" "gx_${module}_nx" "qa_${module}_native"; do
        "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
            -fdata-sections -D__SWITCH__ "-I$nx/include" \
            "-I$root/input" "-I$root/audio" "-I$root/save" \
            -c "$src/$stem.c" -o "$out/$stem.o"
    done
    case "$module" in
        input) lib="$out/libgx_input_hid.a" ;;
        audio) lib="$out/libgx_audio_audout.a" ;;
        save) lib="$out/libgx_save_own.a" ;;
        app) lib="$out/libgx_app_lifecycle.a" ;;
        perf) lib="$out/libgx_perf_telemetry.a" ;;
        parts) lib="$out/libgx_parts_readonly.a" ;;
    esac
    "$ar" rcsD "$lib" "$out/gx_$module.o" "$out/gx_${module}_nx.o"
    elf="$out/$module-link-only.elf"
    if [ "$module" = app ]; then
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_app_native.o" "$lib" \
            "$out/libgx_input_hid.a" "$out/libgx_audio_audout.a" \
            "$out/libgx_save_own.a" "-L$nx/lib" -lnx -o "$elf"
    else
        "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
            "$out/qa_${module}_native.o" "$lib" "-L$nx/lib" -lnx -o "$elf"
    fi
    unresolved=$("$nm" -u "$elf")
    if [ -n "$unresolved" ]; then
        printf '%s: unexpected undefined symbols:\n%s\n' "$module" "$unresolved" >&2
        exit 1
    fi
    printf '%s: native link passed (not executed)\n' "$module"
done

# Consolidated synthetic smoke: seven existing portable cores, no providers.
src="$root/smoke"
if [ "$mode" != link ]; then
    exe="$out/qa_smoke"
    "$cc" -std=c11 -Wall -Wextra -Werror -pthread "$@" \
        "-I$root/input" "-I$root/audio" "-I$root/save" "-I$root/app" \
        "-I$root/perf" "-I$root/budget" "-I$root/diag_journal" \
        "$root/input/gx_input.c" "$root/audio/gx_audio.c" "$root/save/gx_save.c" \
        "$root/app/gx_app.c" "$root/perf/gx_perf.c" "$root/budget/gx_budget.c" \
        "$root/diag_journal/gx_diag_journal.c" "$src/qa_smoke.c" -o "$exe"
    smoke_case() {
        label=$1 expected=$2 counts=$3 terminal=$4
        shift 4
        log="$out/smoke-$label.log"
        actual=0
        "$exe" "$@" >"$log" 2>"$out/smoke-$label.err" || actual=$?
        if [ "$actual" -ne "$expected" ]; then
            cat "$log" "$out/smoke-$label.err" >&2
            printf 'smoke %s: expected exit %s, got %s\n' "$label" "$expected" "$actual" >&2
            return 1
        fi
        if [ "$label" = fail ]; then
            [ "$(wc -l <"$out/smoke-$label.err")" -eq 1 ]
            grep -F "FAIL ambiguous fake audio append:" "$out/smoke-$label.err" >/dev/null
        else
            [ ! -s "$out/smoke-$label.err" ]
        fi
        grep -Fx "$counts" "$log" >/dev/null
        grep -Fx "$terminal" "$log" >/dev/null
        if [ "$expected" -eq 0 ]; then
            grep -Fx 'PASS consolidated own smoke 3/3 scenarios; 16916 checks; logical budget and invented ticks ONLY; NOT game/GPU/FPS.' "$log" >/dev/null
            cat "$log"
        else
            grep -F 'INCOMPLETE consolidated own smoke;' "$log" >/dev/null
            if grep -F 'PASS consolidated own smoke' "$log" >/dev/null; then
                printf 'smoke %s: unexpected consolidated PASS\n' "$label" >&2
                return 1
            fi
            printf 'smoke %s: expected exit %s and terminal journal event\n' "$label" "$expected"
        fi
    }
    smoke_case normal 0 'counts stage=3 start=3 pass=3 fail=0 timeout=0 cancel=0' \
        '9 integration pass none'
    smoke_case fail 1 'counts stage=2 start=2 pass=1 fail=1 timeout=0 cancel=0' \
        '6 integration fail assertion' --inject-fail
    smoke_case cancel-selected 3 'counts stage=2 start=1 pass=1 fail=0 timeout=0 cancel=1' \
        '5 integration cancel requested' --cancel-selected
    smoke_case cancel-running 3 'counts stage=2 start=2 pass=1 fail=0 timeout=0 cancel=1' \
        '6 integration cancel requested' --cancel-running
    smoke_case deadline 4 'counts stage=2 start=2 pass=1 fail=0 timeout=1 cancel=0' \
        '6 integration timeout deadline' --deadline-expired
else
    # Paths may contain spaces: enumerate object arguments explicitly below.
    for core in input audio save app perf budget diag_journal; do
        "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
            -fdata-sections -D__SWITCH__ "-I$nx/include" \
            "-I$root/input" "-I$root/audio" "-I$root/save" "-I$root/$core" \
            -c "$root/$core/gx_$core.c" -o "$out/smoke_$core.o"
    done
    "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
        -fdata-sections -D__SWITCH__ "-I$nx/include" "-I$root/input" \
        "-I$root/audio" "-I$root/save" "-I$root/app" "-I$root/perf" \
        "-I$root/budget" "-I$root/diag_journal" -c "$src/qa_smoke.c" -o "$out/qa_smoke.o"
    elf="$out/smoke-link-only.elf"
    "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
        "$out/qa_smoke.o" "$out/smoke_input.o" "$out/smoke_audio.o" \
        "$out/smoke_save.o" "$out/smoke_app.o" "$out/smoke_perf.o" \
        "$out/smoke_budget.o" "$out/smoke_diag_journal.o" "-L$nx/lib" -lnx -o "$elf"
    unresolved=$("$nm" -u "$elf")
    if [ -n "$unresolved" ]; then
        printf 'smoke: unexpected undefined symbols:\n%s\n' "$unresolved" >&2
        exit 1
    fi
    printf 'smoke: native link passed (synthetic QA, not executed)\n'
fi

# Owned multipart + dispatch integration: only the two existing portable cores.
src="$root/dispatch"
if [ "$mode" != link ]; then
    exe="$out/qa_parts_dispatch"
    "$cc" -std=c11 -Wall -Wextra -Werror -pedantic -pthread "$@" \
        "-I$root/parts" "-I$root/dispatch" \
        "$root/parts/gx_parts.c" "$src/gx_dispatch.c" \
        "$src/qa_parts_dispatch.c" -o "$exe"
    "$exe"
else
    "$cc" "$@" -std=c11 -Wall -Wextra -Werror -O2 -ffunction-sections \
        -fdata-sections -D__SWITCH__ "-I$nx/include" \
        "-I$root/parts" "-I$root/dispatch" \
        -c "$src/qa_parts_dispatch.c" -o "$out/qa_parts_dispatch.o"
    elf="$out/parts-dispatch-link-only.elf"
    "$cc" "$@" "-specs=$nx/switch.specs" -Wl,--no-relax,--no-undefined \
        "$out/qa_parts_dispatch.o" "$out/gx_parts.o" "$out/gx_dispatch.o" \
        "-L$nx/lib" -lnx -o "$elf"
    unresolved=$("$nm" -u "$elf")
    if [ -n "$unresolved" ]; then
        printf 'parts-dispatch: unexpected undefined symbols:\n%s\n' "$unresolved" >&2
        exit 1
    fi
    printf 'parts-dispatch: native link passed (synthetic QA, not executed)\n'
fi
