#include "purple/purple_call_snapshot_render.h"

#include "purple/purple_call_collage_layout.h"
#include "purple/purple_call_snapshot_name.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QLockFile>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <memory>

extern "C" {
#include <libswscale/swscale.h>
} // extern "C"

namespace Purple::CallSnapshot {
namespace {

QImage Convert(const Frame &frame) {
	auto image = QImage(frame.yuvSize, QImage::Format_RGB32);
	if (image.isNull()) {
		return {};
	}
	const auto width = image.width();
	const auto height = image.height();
	const auto bgra = (Q_BYTE_ORDER == Q_LITTLE_ENDIAN)
		? AV_PIX_FMT_BGRA
		: AV_PIX_FMT_ARGB;
	const auto context = std::unique_ptr<SwsContext, decltype(&sws_freeContext)>(
		sws_getContext(
			width, height, AV_PIX_FMT_YUV420P,
			width, height, bgra, SWS_BILINEAR,
			nullptr, nullptr, nullptr),
		&sws_freeContext);
	if (!context) {
		return {};
	}
	const auto input = std::array{
		reinterpret_cast<const uint8_t*>(frame.planes[0].constData()),
		reinterpret_cast<const uint8_t*>(frame.planes[1].constData()),
		reinterpret_cast<const uint8_t*>(frame.planes[2].constData()),
		static_cast<const uint8_t*>(nullptr),
	};
	const auto strides = std::array{
		frame.strides[0], frame.strides[1], frame.strides[2], 0,
	};
	const auto output = std::array<uint8_t*, 4>{ image.bits() };
	const auto outputStride = std::array<int, 4>{ int(image.bytesPerLine()) };
	const auto converted = sws_scale(
		context.get(), input.data(), strides.data(), 0, height,
		output.data(), outputStride.data());
	return (converted == height) ? image : QImage();
}

void DrawLabel(QPainter &painter, const QRect &rect, const QString &label) {
	auto font = painter.font();
	font.setPixelSize(std::clamp(rect.height() / 17, 10, 48));
	painter.setFont(font);
	const auto metrics = painter.fontMetrics();
	const auto inset = metrics.height() / 2;
	const auto text = metrics.elidedText(label, Qt::ElideRight, rect.width() - 4 * inset);
	if (text.isEmpty() || rect.height() < 3 * metrics.height()) {
		return;
	}
	const auto pill = QRect(
		rect.x() + inset,
		rect.y() + rect.height() - inset - metrics.height() * 3 / 2,
		metrics.horizontalAdvance(text) + 2 * inset,
		metrics.height() * 3 / 2);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, 160));
	painter.drawRoundedRect(pill, pill.height() / 2., pill.height() / 2.);
	painter.setPen(Qt::white);
	painter.drawText(pill, Qt::AlignCenter, text);
}

} // namespace

Collage Compose(std::vector<Frame> frames, QColor background) {
	auto smallTiles = 0;
	for (auto &frame : frames) {
		if (frame.image.isNull()) {
			frame.image = Convert(frame);
		}
		if (!frame.image.isNull() && frame.image.height() < frame.requestedHeight) {
			++smallTiles;
		}
		if (frame.rotation && !frame.image.isNull()) {
			frame.image = frame.image.transformed(QTransform().rotate(frame.rotation));
		}
		frame.image.setDevicePixelRatio(1.);
	}
	std::erase_if(frames, [](const Frame &frame) { return frame.image.isNull(); });
	if (frames.empty()) {
		return {};
	}
	auto tiles = std::vector<Tile>();
	tiles.reserve(frames.size());
	for (const auto &frame : frames) {
		tiles.push_back({ frame.image.size(), frame.screen });
	}
	const auto layout = Arrange(tiles);
	auto image = QImage(layout.size, QImage::Format_RGB32);
	if (image.isNull()) {
		return {};
	}
	image.fill(background);
	auto painter = QPainter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	const auto radius = (frames.size() == 1)
		? 0.
		: std::min(image.width(), image.height()) * 0.018;
	for (auto i = size_t(0); i != frames.size(); ++i) {
		const auto &rect = layout.tiles[i];
		const auto &frame = frames[i];
		auto clip = QPainterPath();
		clip.addRoundedRect(QRectF(rect), radius, radius);
		painter.setClipPath(clip);
		painter.drawImage(rect, frame.image);
		if (!frame.label.isEmpty()) {
			DrawLabel(painter, rect, frame.label);
		}
	}
	painter.end();
	return { std::move(image), int(frames.size()), smallTiles };
}

SavedFiles Save(
		const QImage &best,
		const QImage &instant,
		const QString &folder,
		bool png,
		const QDateTime &localTime) {
	const auto pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
	const auto expanded = folder.isEmpty()
		? QDir(pictures.isEmpty() ? QDir::homePath() : pictures)
			.filePath(QStringLiteral("Purple Telegram/Call Snapshots"))
		: (folder == QStringLiteral("~"))
		? QDir::homePath()
		: folder.startsWith(QStringLiteral("~/"))
		? QDir::home().filePath(folder.mid(2))
		: folder;
	const auto dir = QDir(expanded);
	if (!QDir().mkpath(dir.absolutePath())) {
		return {};
	}
	auto lock = QLockFile(dir.filePath(QStringLiteral(".purple-call-snapshot.lock")));
	if (!lock.tryLock(1000)) {
		return {};
	}
	const auto names = SnapshotNames(
		localTime, png, !instant.isNull(), [&](const QString &candidate) {
			const auto info = QFileInfo(dir, candidate);
			return info.exists() || info.isSymLink();
		});
	const auto write = [&](const QImage &image, const QString &name) {
		const auto path = dir.absoluteFilePath(name);
		auto output = QSaveFile(path);
		return (output.open(QIODevice::WriteOnly)
			&& image.save(&output, png ? "PNG" : "JPEG", png ? -1 : 92)
			&& output.commit()) ? path : QString();
	};
	return {
		.instant = instant.isNull() ? QString() : write(instant, names.instant),
		.best = write(best, names.best),
		.paired = !instant.isNull(),
	};
}

} // namespace Purple::CallSnapshot
