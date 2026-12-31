#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d "${TMPDIR:-/tmp}/purple-download-pick.XXXXXX")"
trap 'rm -rf "${work}"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror -I"${root}/Telegram/SourceFiles" \
  "${root}/purple/test_download_pick.cpp" -o "${work}/pick"
"${work}/pick"
