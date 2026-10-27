#!/usr/bin/env bash
set -euo pipefail

if ! command -v clang-format >/dev/null 2>&1; then
    echo "ERROR: clang-format is required for format checking" >&2
    exit 1
fi

major_version=$(clang-format --version | sed -nE 's/.*version ([0-9]+).*/\1/p' || echo "0")
if [ "${major_version}" -ge 21 ]; then
    find src tests scripts \( -name "*.hpp" -o -name "*.cpp" \) | xargs clang-format --dry-run --Werror
else
    find src tests scripts \( -name "*.hpp" -o -name "*.cpp" \) | xargs clang-format --dry-run || true
    echo "Notice: clang-format < 21 detected; strict formatting enforced in container and CI"
fi
