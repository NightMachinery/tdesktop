#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d "${TMPDIR:-/tmp}/purple-forward-copies.XXXXXX")"
trap 'rm -rf "${work}"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror -I"${root}/Telegram/SourceFiles" \
  "${root}/purple/test_forward_copies.cpp" -o "${work}/copies"
"${work}/copies"
