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

for module in input audio save app perf parts budget diag_journal dispatch; do
    src="$root/$module"
    if [ "$mode" != link ]; then
        exe="$out/qa_$module"
        if [ "$module" = app ]; then
            "$cc" -std=c11 -Wall -Wextra -Werror "$@" \
                "-I$root/input" "-I$root/audio" "-I$root/save" \
                "$src/gx_app.c" "$src/qa_app.c" \
                "$root/input/gx_input.c" "$root/audio/gx_audio.c" \
                "$root/save/gx_save.c" -o "$exe"
        elif [ "$module" = parts ] || [ "$module" = diag_journal ] || [ "$module" = dispatch ]; then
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
