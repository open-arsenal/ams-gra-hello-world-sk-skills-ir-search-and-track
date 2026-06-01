#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <<ir_mel_library.so>>" >&2
    exit 2
fi

lib="$1"
expected_symbols=(
    getControl
)

allowed_optional_symbols=(
    getAPI_Manager
    getBuffer
    createTrackChannel
    createC2Channel
    createHealthStatusChannel
    createImageChannel
    createInstrumentationChannel
    createSchedulingChannel
    createStackedImageChannel
)

require_tool() {
    local tool="$1"
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "ERROR: $tool is required for GRA IR MEL artifact validation" >&2
        exit 1
    fi
}

expected_machine() {
    case "$(uname -m)" in
        x86_64)
            printf '%s\n' "Advanced Micro Devices X86-64"
            ;;
        aarch64|arm64)
            printf '%s\n' "AArch64"
            ;;
        *)
            echo "ERROR: unsupported validation host architecture: $(uname -m)" >&2
            exit 1
            ;;
    esac
}

require_tool readelf
require_tool nm

if [ ! -e "$lib" ]; then
    echo "ERROR: GRA IR MEL library missing: $lib" >&2
    echo "Place <ir_mel_library.so> at $lib or set IR_MEL_LIBRARY_PATH to the staged path." >&2
    exit 1
fi

if [ ! -f "$lib" ]; then
    echo "ERROR: GRA IR MEL path is not a regular file: $lib" >&2
    exit 1
fi

if [ ! -s "$lib" ]; then
    echo "ERROR: GRA IR MEL library is empty: $lib" >&2
    exit 1
fi

if ! readelf -h "$lib" >/tmp/ir_mel_readelf_header.$$ 2>/tmp/ir_mel_readelf_error.$$; then
    echo "ERROR: GRA IR MEL library is not a readable ELF shared object: $lib" >&2
    cat /tmp/ir_mel_readelf_error.$$ >&2 || true
    rm -f /tmp/ir_mel_readelf_header.$$ /tmp/ir_mel_readelf_error.$$
    exit 1
fi
header=$(cat /tmp/ir_mel_readelf_header.$$)
rm -f /tmp/ir_mel_readelf_header.$$ /tmp/ir_mel_readelf_error.$$

if ! printf '%s\n' "$header" | grep -Eq 'Type:[[:space:]]+DYN \(Shared object file\)'; then
    echo "ERROR: GRA IR MEL artifact is not an ELF shared object: $lib" >&2
    exit 1
fi

machine=$(printf '%s\n' "$header" | awk -F: '/Machine:/ { sub(/^[[:space:]]+/, "", $2); print $2; exit }')
expected=$(expected_machine)
if [ "$machine" != "$expected" ]; then
    echo "ERROR: GRA IR MEL library architecture mismatch: expected $expected, found $machine" >&2
    exit 1
fi

expected_sorted=$(printf '%s\n' "${expected_symbols[@]}" | sort)
allowed_optional_sorted=$(printf '%s\n' "${allowed_optional_symbols[@]}" | sort)
actual_sorted=$(nm -D --defined-only "$lib" | awk '{ print $3 }' | sed '/^$/d' | sort)

# Unexpected exports are those that are in actual but not in expected AND not in allowed
unexpected=$(comm -13 <(printf '%s\n' "$expected_sorted") <(printf '%s\n' "$actual_sorted") | comm -13 <(printf '%s\n' "$allowed_optional_sorted") - || true)
missing=$(comm -23 <(printf '%s\n' "$expected_sorted") <(printf '%s\n' "$actual_sorted") || true)

if [ -n "$unexpected" ] || [ -n "$missing" ]; then
    echo "ERROR: $lib exports symbols outside the GRA IR MEL factory boundary" >&2
    if [ -n "$unexpected" ]; then
        echo "Unexpected exports:" >&2
        printf '  %s\n' $unexpected >&2
    fi
    if [ -n "$missing" ]; then
        echo "Missing expected exports:" >&2
        printf '  %s\n' $missing >&2
    fi
    exit 1
fi

echo "OK: $lib is a valid GRA IR MEL artifact"
