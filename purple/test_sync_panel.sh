#!/usr/bin/env bash
set -euo pipefail

Root="$(cd "$(dirname "$0")/.." && pwd)"
QtPrefix="${QtPrefix:-/opt/homebrew/opt/qt}"
QtInclude="${QtPrefix}/include"
QtLib="${QtPrefix}/lib"

if [[ ! -d "${QtInclude}/QtCore" && -d "${QtLib}/QtCore.framework/Headers" ]]; then
	QtFlags=(-F "${QtLib}" -I "${QtLib}/QtCore.framework/Headers"
		-framework QtCore -framework QtGui -framework QtWidgets)
else
	QtFlags=(-I "${QtInclude}" -I "${QtInclude}/QtCore"
		-I "${QtInclude}/QtGui" -I "${QtInclude}/QtWidgets"
		-L "${QtLib}" -lQt6Core -lQt6Gui -lQt6Widgets)
fi

Bin="$(mktemp "${TMPDIR:-/tmp}/test_sync_panel.XXXXXX")"
trap 'rm -f "${Bin}"' EXIT

clang++ -std=c++20 -Wall -Wextra -Werror \
	-I "${Root}/Telegram/SourceFiles" \
	"${Root}/purple/test_sync_panel.cpp" \
	"${QtFlags[@]}" -Wl,-rpath,"${QtLib}" \
	-o "${Bin}"
"${Bin}"
