#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QString>

namespace Purple::CallSnapshot {

struct FileNames {
	QString instant;
	QString best;
};

[[nodiscard]] inline FileNames SnapshotNames(
		const QDateTime &localTime,
		bool png,
		bool pair,
		const auto &exists) {
	const auto base = localTime.toString(QStringLiteral("'Call' yyyy-MM-dd 'at' HH.mm.ss"));
	const auto extension = png ? QStringLiteral(".png") : QStringLiteral(".jpg");
	for (auto suffix = 1;; ++suffix) {
		const auto stem = suffix == 1
			? base
			: base + QStringLiteral(" (%1)").arg(suffix);
		auto names = pair
			? FileNames{
				stem + QStringLiteral(" instant") + extension,
				stem + QStringLiteral(" best") + extension,
			}
			: FileNames{ {}, stem + extension };
		if ((!pair || !exists(names.instant)) && !exists(names.best)) {
			return names;
		}
	}
}

} // namespace Purple::CallSnapshot
