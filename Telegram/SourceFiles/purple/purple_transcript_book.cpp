/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_transcript_book.h"

#include <QtCore/QDataStream>
#include <QtCore/QIODevice>

namespace Purple {
namespace {

constexpr auto kMagic = quint32(0x50545231);
constexpr auto kStreamVersion = QDataStream::Qt_5_1;

} // namespace

const Transcript *TranscriptBook::find(const TranscriptKey &key) const {
	const auto i = _entries.find(key);
	return (i != end(_entries)) ? &i->second : nullptr;
}

bool TranscriptBook::put(const TranscriptKey &key, Transcript value) {
	if (value.text.isEmpty()) {
		return false;
	}
	const auto i = _entries.find(key);
	if (i == end(_entries)) {
		_entries.emplace(key, std::move(value));
		return true;
	} else if ((value.local && !i->second.local) || i->second == value) {
		return false;
	}
	i->second = std::move(value);
	return true;
}

bool TranscriptBook::remove(const TranscriptKey &key) {
	return _entries.erase(key) > 0;
}

bool TranscriptBook::removeIf(
		const std::function<bool(const TranscriptKey &)> &test) {
	return std::erase_if(_entries, [&](const auto &entry) {
		return test(entry.first);
	}) > 0;
}

bool TranscriptBook::removeExpired(std::int32_t now) {
	return std::erase_if(_entries, [&](const auto &entry) {
		return entry.second.destroyAt && (entry.second.destroyAt <= now);
	}) > 0;
}

QByteArray TranscriptBook::encode() const {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	stream.setVersion(kStreamVersion);
	stream << kMagic << qint32(_entries.size());
	for (const auto &[key, value] : _entries) {
		stream
			<< quint64(key.user)
			<< quint64(key.peer)
			<< qint64(key.message)
			<< value.text
			<< quint64(value.cloudId)
			<< qint32(value.destroyAt)
			<< qint32(value.local ? 1 : 0)
			<< qint32(value.units.size());
		for (const auto &unit : value.units) {
			stream
				<< qint32(unit.from)
				<< qint32(unit.till)
				<< qint32(unit.startMs)
				<< qint32(unit.endMs);
		}
	}
	return result;
}

std::optional<TranscriptBook> TranscriptBook::Decode(
		const QByteArray &bytes) {
	auto stream = QDataStream(bytes);
	stream.setVersion(kStreamVersion);
	auto magic = quint32();
	auto count = qint32();
	stream >> magic >> count;
	if (stream.status() != QDataStream::Ok || magic != kMagic || count < 0) {
		return std::nullopt;
	}
	auto result = TranscriptBook();
	for (auto i = 0; i != count; ++i) {
		auto user = quint64();
		auto peer = quint64();
		auto message = qint64();
		auto cloudId = quint64();
		auto destroyAt = qint32();
		auto local = qint32();
		auto units = qint32();
		auto value = Transcript();
		stream
			>> user
			>> peer
			>> message
			>> value.text
			>> cloudId
			>> destroyAt
			>> local
			>> units;
		for (auto j = 0; j < units; ++j) {
			auto from = qint32();
			auto till = qint32();
			auto startMs = qint32();
			auto endMs = qint32();
			stream >> from >> till >> startMs >> endMs;
			if (stream.status() != QDataStream::Ok
				|| from < 0
				|| till < from
				|| till > value.text.size()) {
				return std::nullopt;
			}
			value.units.push_back({ from, till, startMs, endMs });
		}
		if (stream.status() != QDataStream::Ok || units < 0) {
			return std::nullopt;
		}
		value.cloudId = cloudId;
		value.destroyAt = destroyAt;
		value.local = (local == 1);
		result._entries.emplace(
			TranscriptKey{ user, peer, message },
			std::move(value));
	}
	return stream.atEnd() ? std::make_optional(std::move(result)) : std::nullopt;
}

} // namespace Purple
