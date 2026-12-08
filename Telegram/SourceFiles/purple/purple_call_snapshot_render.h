#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include <array>
#include <vector>

namespace Purple::CallSnapshot {

struct Frame {
	QImage image;
	QSize yuvSize;
	std::array<QByteArray, 3> planes;
	std::array<int, 3> strides = {};
	int rotation = 0;
	bool screen = false;
	int requestedHeight = 0;
	QString label;
};

struct Collage {
	QImage image;
	int tiles = 0;
	int smallTiles = 0;
};

[[nodiscard]] Collage Compose(
	std::vector<Frame> frames,
	QColor background);

struct SavedFiles {
	QString instant;
	QString best;
	bool paired = false;
};

[[nodiscard]] SavedFiles Save(
	const QImage &best,
	const QImage &instant,
	const QString &folder,
	bool png,
	const QDateTime &localTime);

} // namespace Purple::CallSnapshot
