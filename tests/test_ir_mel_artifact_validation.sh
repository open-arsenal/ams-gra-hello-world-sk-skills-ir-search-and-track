#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 5 ]; then
    echo "usage: $0 <validator> <valid-lib> <missing-export-lib> <unexpected-export-lib> <makefile>" >&2
    exit 2
fi

validator="$1"
valid_lib="$2"
missing_export_lib="$3"
unexpected_export_lib="$4"
makefile="$5"
workdir=$(mktemp -d "${TMPDIR:-/tmp}/irst-ir-mel-artifact-test.XXXXXX")
trap 'rm -rf "$workdir"' EXIT

run_expect_success() {
    local name="$1"
    shift
    if ! output=$("$@" 2>&1); then
        echo "FAIL: expected success for $name" >&2
        echo "$output" >&2
        exit 1
    fi
}

run_expect_failure() {
    local name="$1"
    local expected="$2"
    shift 2
    set +e
    output=$("$@" 2>&1)
    status=$?
    set -e
    if [ "$status" -eq 0 ]; then
        echo "FAIL: expected failure for $name" >&2
        echo "$output" >&2
        exit 1
    fi
    if [[ "$output" != *"$expected"* ]]; then
        echo "FAIL: expected '$expected' in output for $name" >&2
        echo "$output" >&2
        exit 1
    fi
}

run_expect_failure "missing file" "library missing" "$validator" "$workdir/missing/libir_mel.so"

empty="$workdir/empty.so"
: > "$empty"
run_expect_failure "empty file" "library is empty" "$validator" "$empty"

not_elf="$workdir/not-elf.so"
printf 'not an elf shared object\n' > "$not_elf"
run_expect_failure "non-ELF file" "not a readable ELF" "$validator" "$not_elf"

wrong_arch="$workdir/wrong-arch.so"
cp "$valid_lib" "$wrong_arch"
python3 - "$wrong_arch" <<'PY'
import pathlib
import platform
import sys
path = pathlib.Path(sys.argv[1])
data = bytearray(path.read_bytes())
# ELF e_machine is a little-endian 16-bit field at offset 18.
machine = platform.machine()
replacement = 0x3E if machine in {"aarch64", "arm64"} else 0xB7
if machine in {"x86_64"}:
    replacement = 0xB7
elif machine in {"aarch64", "arm64"}:
    replacement = 0x3E
else:
    replacement = 0xFFFF
data[18:20] = replacement.to_bytes(2, "little")
path.write_bytes(data)
PY
run_expect_failure "wrong architecture" "architecture mismatch" "$validator" "$wrong_arch"

run_expect_failure "missing export" "Missing expected exports" "$validator" "$missing_export_lib"
run_expect_failure "unexpected export" "Unexpected exports" "$validator" "$unexpected_export_lib"
run_expect_success "valid artifact" "$validator" "$valid_lib"

run_expect_success "canonical runtime artifact path" make -s -f "$makefile" ir-mel-runtime-artifact-path-check
run_expect_failure \
    "non-canonical runtime artifact path" \
    "runtime image builds require IR_MEL_LIBRARY_PATH=vendor/libs/libir_mel.so" \
    make -s -f "$makefile" ir-mel-runtime-artifact-path-check IR_MEL_LIBRARY_PATH="$workdir/alternate/libir_mel.so"
