#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
qt="${QtPrefix:-$(brew --prefix qt)}"
work="$(mktemp -d "${TMPDIR:-/tmp}/purple-text-shape.XXXXXX")"
trap 'rm -rf "${work}"' EXIT
version="$("${qt}/bin/qmake" -query QT_VERSION 2>/dev/null || "${qt}/bin/qtpaths" --qt-version)"
includes=(-F"${qt}/lib" -I"${root}/Telegram/lib_ui")
for module in QtCore QtGui; do
  headers="${qt}/lib/${module}.framework/Headers"
  includes+=(-I"${headers}" -I"${headers}/${version}" -I"${headers}/${version}/${module}")
done
clang++ -std=c++20 -O2 -Wall -Wextra "${includes[@]}" \
  "${root}/purple/test_text_shape_cache.cpp" \
  "${root}/Telegram/lib_ui/ui/text/text_shape_cache.cpp" \
  -framework QtCore -framework QtGui -Wl,-rpath,"${qt}/lib" \
  -o "${work}/shape"
QT_QPA_PLATFORM_PLUGIN_PATH="${qt}/plugins/platforms" QT_QPA_PLATFORM=offscreen "${work}/shape"
