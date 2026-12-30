#include "purple/purple_emoji_export_store.h"

#include "base/basic_types.h"
#include "purple/purple_emoji_export_path.h"
#include "purple/purple_emoji_large.h"
#include "purple/purple_emoji_large_store.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtGui/QPainter>
#include <algorithm>

namespace Purple {
namespace {

bool SafeDirectory(const QString &path, bool create) {
	if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path) {
		return false;
	}
	auto info = QFileInfo(path);
	while (!info.isRoot()) {
		if (info.isSymLink() || (info.exists() && !info.isDir())) {
			return false;
		}
		info = QFileInfo(info.absolutePath());
	}
	return QDir(path).exists() || (create && QDir().mkpath(path));
}

bool SafeExport(const QString &directory, bool create) {
	return QFileInfo(directory).fileName() == u"emoji-export"_q
		&& SafeDirectory(directory, create)
		&& SafeDirectory(directory + u"/png"_q, create);
}

bool AtomicWrite(const QString &path, const QByteArray &bytes,
		const std::function<bool()> &current,
		std::optional<EmojiExportDirectoryIdentity> parent = {}) {
	if (!parent) parent = EmojiExportDirectoryId(QFileInfo(path).absolutePath());
	if (!parent || (current && !current()) || QFileInfo(path).isSymLink()
		|| !EmojiExportParentMatches(path, parent)) return false;
	auto file = QSaveFile(path);
	file.setDirectWriteFallback(false);
	return file.open(QIODevice::WriteOnly)
		&& file.write(bytes) == bytes.size()
		&& (!current || current())
		&& EmojiExportParentMatches(path, parent)
		&& file.commit();
}

bool OwnedPng(const QString &name) {
	const auto suffix = u"-128.png"_q;
	if (!name.endsWith(suffix)) {
		return false;
	}
	const auto number = name.chopped(suffix.size());
	auto ok = false;
	const auto id = number.toULongLong(&ok);
	return ok && id && QString::number(id) == number;
}

struct StaleScan {
	QString directory;
	std::optional<EmojiExportDirectoryIdentity> parent;
	std::unique_ptr<QDirIterator> iterator;
	QSet<QString> keep;
	bool mixed = false;
};
thread_local QString StaleSwept;

bool RemoveStale(const QString &directory, const QSet<QString> &keep,
		const std::function<bool()> &current) {
	thread_local auto scan = StaleScan();
	StaleSwept.clear();
	const auto path = directory + u"/png"_q;
	const auto parent = EmojiExportDirectoryId(path);
	if (!parent) return false;
	if (scan.directory != directory || scan.parent != parent) scan = {};
	if (!scan.iterator) {
		scan.directory = directory;
		scan.parent = parent;
		scan.iterator = std::make_unique<QDirIterator>(path,
			QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System | QDir::Hidden);
		scan.keep = keep;
	} else if (scan.keep != keep) {
		scan.mixed = true;
	}
	for (auto count = size_t(0); count < kEmojiExportMaintenancePage
		&& scan.iterator->hasNext(); ++count) {
		if (current && !current()) { scan = {}; return false; }
		scan.iterator->next();
		const auto info = scan.iterator->fileInfo();
		const auto name = info.fileName();
		if (OwnedPng(name) && !keep.contains(name) && (info.isFile() || info.isSymLink())
			&& !RemoveEmojiExportFile(info.absoluteFilePath(), parent, current)) return false;
	}
	if (!scan.iterator->hasNext()) {
		if (!scan.mixed) StaleSwept = directory;
		scan = {};
	}
	return !current || current();
}

}

void EmojiExportReuse::clear() {
	_drawn.clear();
}

void EmojiExportReuse::drawn(quint64 id, bool wantLarge, bool haveLarge) {
	_drawn[id] = { .noLarge = wantLarge && !haveLarge };
}

void EmojiExportReuse::published(const std::vector<EmojiExportEntry> &entries) {
	for (auto &[id, drawn] : _drawn) drawn.entry.reset();
	for (const auto &entry : entries) {
		const auto i = _drawn.find(entry.id);
		if (i != _drawn.end()) i->second.entry = entry;
	}
	std::erase_if(_drawn, [](const auto &pair) { return !pair.second.entry; });
}

const EmojiExportEntry *EmojiExportReuse::find(
		quint64 id,
		bool textColor,
		bool wantLarge) const {
	const auto i = _drawn.find(id);
	if (i == _drawn.end() || !i->second.entry
		|| i->second.entry->textColor != textColor
		|| (wantLarge && !i->second.noLarge && i->second.entry->large.isEmpty())) {
		return nullptr;
	}
	return &*i->second.entry;
}

quint64 EmojiExportEpoch::begin() {
	_active = true;
	return ++_generation;
}

void EmojiExportEpoch::revoke() {
	_active = false;
	++_generation;
}

bool EmojiExportEpoch::accepts(quint64 token) const {
	return _active && token == _generation;
}

QString EmojiExportDirectory(
		const QString &home,
		const QString &workdir,
		const QString &defaultWorkdir) {
	if (!QDir::isAbsolutePath(home) || !QDir::isAbsolutePath(workdir)) {
		return {};
	}
	const auto working = QDir::cleanPath(workdir);
	return (QDir::isAbsolutePath(defaultWorkdir)
		&& working == QDir::cleanPath(defaultWorkdir))
		? QDir::cleanPath(home) + u"/Library/Application Support/Purple/emoji-export"_q
		: working + u"/emoji-export"_q;
}

QString LegacyEmojiExportDirectory(
		const QString &home,
		const QString &workdir,
		const QString &defaultWorkdir) {
	return QDir::isAbsolutePath(home) && QDir::isAbsolutePath(workdir)
		&& QDir::isAbsolutePath(defaultWorkdir)
		&& QDir::cleanPath(workdir) == QDir::cleanPath(defaultWorkdir)
		? QDir::cleanPath(home) + u"/Library/Caches/Purple/emoji-export"_q
		: QString();
}

bool EmojiExportFilesPresent(
		const QString &directory,
		const std::vector<EmojiExportEntry> &entries,
		size_t &cursor,
		size_t limit) {
	const auto catalog = QFileInfo(directory + u"/catalog.json"_q);
	if (!SafeExport(directory, false) || !catalog.isFile()
		|| catalog.isSymLink() || !catalog.size()) return false;
	if (entries.empty()) { cursor = 0; return true; }
	cursor %= entries.size();
	const auto count = std::min(entries.size(), limit);
	for (auto i = size_t(0); i != count; ++i) {
		const auto info = QFileInfo(directory + '/' + EmojiExportPngName(entries[cursor].id));
		cursor = (cursor + 1) % entries.size();
		if (!info.isFile() || info.isSymLink() || !info.size()) return false;
	}
	return true;
}

QString EmojiExportPngName(quint64 id) {
	return u"png/"_q + QString::number(id)
		+ u"-128.png"_q;
}

std::vector<EmojiExportEntry> UniqueEmojiExportEntries(
		const std::vector<EmojiExportEntry> &entries) {
	auto result = std::vector<EmojiExportEntry>();
	auto seen = QSet<quint64>();
	for (auto entry : entries) {
		if (!entry.id || seen.contains(entry.id)) {
			continue;
		}
		seen.insert(entry.id);
		if (entry.recentRank && *entry.recentRank <= 0) {
			entry.recentRank = std::nullopt;
		}
		result.push_back(std::move(entry));
	}
	return result;
}

QJsonObject EmojiExportCatalog(
		const std::vector<EmojiExportEntry> &entries,
		const QDateTime &generatedAt,
		const QString &controlSocket) {
	auto array = QJsonArray();
	for (const auto &entry : UniqueEmojiExportEntries(entries)) {
		auto object = QJsonObject{
			{ u"id"_q, QString::number(entry.id) },
			{ u"alt"_q, entry.alt },
			{ u"setId"_q, QString::number(entry.setId) },
			{ u"setTitle"_q, entry.setTitle },
			{ u"setShortName"_q, entry.setShortName },
			{ u"textColor"_q, entry.textColor },
			{ u"recentRank"_q, entry.recentRank
				? QJsonValue(*entry.recentRank) : QJsonValue(QJsonValue::Null) },
			{ u"png"_q, EmojiExportPngName(entry.id) },
		};
		if (entry.sourceKind == u"tgs"_q || entry.sourceKind == u"webm"_q
			|| entry.sourceKind == u"webp"_q) object.insert(u"sourceKind"_q, entry.sourceKind);
		if (entry.sourcePx && *entry.sourcePx > 0 && *entry.sourcePx <= kEmojiLargePixels) {
			object.insert(u"sourcePx"_q, *entry.sourcePx);
			if (entry.large == EmojiLargePngName(entry.id, *entry.sourcePx)) {
				object.insert(u"large"_q, entry.large);
			}
		}
		if (entry.installed) object.insert(u"installed"_q, *entry.installed);
		array.push_back(std::move(object));
	}
	auto result = QJsonObject{
		{ u"version"_q, 1 },
		{ u"generatedAt"_q, generatedAt.toUTC().toString(Qt::ISODateWithMs) },
		{ u"entries"_q, array },
	};
	if (!controlSocket.isEmpty()) result.insert(u"controlSocket"_q, controlSocket);
	return result;
}

QImage EmojiExportFrame(QImage frame, std::optional<QColor> tint) {
	if (frame.isNull()) {
		return {};
	}
	frame.setDevicePixelRatio(1.);
	if (frame.width() > kEmojiExportPixels || frame.height() > kEmojiExportPixels) {
		frame = frame.scaled(kEmojiExportPixels, kEmojiExportPixels,
			Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}
	if (tint) {
		frame = frame.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		auto painter = QPainter(&frame);
		painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
		painter.fillRect(frame.rect(), *tint);
	}
	auto image = QImage(kEmojiExportPixels, kEmojiExportPixels,
		QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	auto painter = QPainter(&image);
	painter.drawImage((kEmojiExportPixels - frame.width()) / 2,
		(kEmojiExportPixels - frame.height()) / 2, frame);
	return image;
}

bool WriteEmojiExportPng(
		const QString &directory,
		quint64 id,
		const QImage &image,
		const std::function<bool()> &current) {
	if ((current && !current()) || !id || image.size() != QSize(kEmojiExportPixels, kEmojiExportPixels)
		|| !SafeExport(directory, true)) {
		return false;
	}
	const auto parent = EmojiExportDirectoryId(directory + u"/png"_q);
	auto bytes = QByteArray();
	auto buffer = QBuffer(&bytes);
	return buffer.open(QIODevice::WriteOnly)
		&& image.save(&buffer, "PNG")
		&& AtomicWrite(directory + '/' + EmojiExportPngName(id), bytes, current, parent);
}

bool PublishEmojiExportCatalog(
		const QString &directory,
		const std::vector<EmojiExportEntry> &entries,
		const QDateTime &generatedAt,
		const std::function<bool()> &current,
		const QString &controlSocket) {
	if ((current && !current()) || !generatedAt.isValid() || !SafeExport(directory, true)) {
		return false;
	}
	const auto parent = EmojiExportDirectoryId(directory);
	auto verified = entries;
	ValidateEmojiLargeEntries(directory, verified);
	auto keep = QSet<QString>();
	for (const auto &entry : UniqueEmojiExportEntries(verified)) {
		if (current && !current()) return false;
		const auto relative = EmojiExportPngName(entry.id);
		const auto info = QFileInfo(directory + '/' + relative);
		if (!info.isFile() || info.isSymLink()) {
			return false;
		}
		keep.insert(info.fileName());
	}
	if (!AtomicWrite(directory + u"/catalog.json"_q,
		QJsonDocument(EmojiExportCatalog(verified, generatedAt, controlSocket)).toJson(QJsonDocument::Compact), current, parent)) {
		return false;
	}
	return RemoveStale(directory, keep, current);
}

bool EmojiExportStaleSwept(const QString &directory) {
	return !directory.isEmpty() && StaleSwept == directory;
}

bool ClearEmojiExport(const QString &directory,
		const std::function<bool()> &current) {
	auto cleanup = EmojiExportCleanup();
	return cleanup.step(directory, current) == EmojiExportCleanupResult::Done;
}

}
