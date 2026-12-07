#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QString>

namespace Purple::CallSnapshot {

[[nodiscard]] inline QString SnapshotName(
		const QDateTime &localTime,
		bool png,
		const auto &exists) {
	const auto base = localTime.toString(QStringLiteral("'Call' yyyy-MM-dd 'at' HH.mm.ss"));
	const auto extension = png ? QStringLiteral(".png") : QStringLiteral(".jpg");
	auto name = base + extension;
	for (auto suffix = 2; exists(name); ++suffix) {
		name = base + QStringLiteral(" (%1)").arg(suffix) + extension;
	}
	return name;
}

} // namespace Purple::CallSnapshot
