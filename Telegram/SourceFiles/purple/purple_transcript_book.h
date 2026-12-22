/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace Purple {

struct TranscriptKey {
	std::uint64_t user = 0;
	std::uint64_t peer = 0;
	std::int64_t message = 0;

	friend inline auto operator<=>(
		const TranscriptKey &,
		const TranscriptKey &) = default;
};

struct TranscriptUnit {
	std::int32_t from = 0;
	std::int32_t till = 0;
	std::int32_t startMs = 0;
	std::int32_t endMs = 0;

	friend inline bool operator==(
		const TranscriptUnit &,
		const TranscriptUnit &) = default;
};

struct Transcript {
	QString text;
	std::vector<TranscriptUnit> units;
	std::uint64_t cloudId = 0;
	std::int32_t destroyAt = 0;
	bool local = false;

	friend inline bool operator==(
		const Transcript &,
		const Transcript &) = default;
};

class TranscriptBook final {
public:
	[[nodiscard]] const Transcript *find(const TranscriptKey &key) const;
	[[nodiscard]] int size() const {
		return int(_entries.size());
	}

	// Each of these returns whether the book changed.
	bool put(const TranscriptKey &key, Transcript value);
	bool remove(const TranscriptKey &key);
	bool removeIf(const std::function<bool(const TranscriptKey &)> &test);
	bool removeExpired(std::int32_t now);

	[[nodiscard]] QByteArray encode() const;
	[[nodiscard]] static std::optional<TranscriptBook> Decode(
		const QByteArray &bytes);

private:
	std::map<TranscriptKey, Transcript> _entries;

};

} // namespace Purple
