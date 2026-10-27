#!/usr/bin/env bash
set -euo pipefail

if ! command -v clang-format >/dev/null 2>&1; then
    echo "ERROR: clang-format is required for formatting" >&2
    exit 1
fi

find src tests scripts \( -name "*.hpp" -o -name "*.cpp" \) | xargs clang-format -i
