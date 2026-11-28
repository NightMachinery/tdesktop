#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QTimeZone>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace Purple {

enum class DeleteMinePreset {
	All,
	Day,
	Week,
	Month,
	Custom,
};

struct DeleteMineRange {
	int after = 0;
	int before = 0;

	[[nodiscard]] bool contains(int timestamp) const {
		return (!after || timestamp > after)
			&& (!before || timestamp < before);
	}

	[[nodiscard]] bool all() const {
		return !after && !before;
	}
};

enum class DeleteMinePath {
	GroupBatch,
	ChannelBatch,
	ChannelAdmin,
};

inline constexpr auto kDeleteMineBatchSize = 100;

[[nodiscard]] inline int DeleteMineTimerSlice(qint64 remaining) {
	return int(std::clamp<qint64>(
		remaining, 0, std::numeric_limits<int>::max()));
}

[[nodiscard]] inline DeleteMinePath ChooseDeleteMinePath(
		bool supergroup,
		bool canDeleteOthers,
		DeleteMineRange range) {
	return !supergroup
		? DeleteMinePath::GroupBatch
		: (canDeleteOthers && range.all())
		? DeleteMinePath::ChannelAdmin
		: DeleteMinePath::ChannelBatch;
}

[[nodiscard]] inline std::optional<DeleteMineRange> DeleteMineBounds(
		qint64 inclusiveStart,
		qint64 exclusiveEnd) {
	if (inclusiveStart < 0
		|| inclusiveStart >= exclusiveEnd
		|| exclusiveEnd > std::numeric_limits<int>::max()) {
		return std::nullopt;
	}
	return DeleteMineRange{
		.after = inclusiveStart ? int(inclusiveStart - 1) : 0,
		.before = int(exclusiveEnd),
	};
}

[[nodiscard]] inline std::optional<DeleteMineRange> DeleteMinePresetRange(
		DeleteMinePreset preset,
		qint64 now) {
	constexpr auto kDaySeconds = 24 * 60 * 60;
	switch (preset) {
	case DeleteMinePreset::All: return DeleteMineRange();
	case DeleteMinePreset::Day:
		return DeleteMineBounds(now - kDaySeconds, now + 1);
	case DeleteMinePreset::Week:
		return DeleteMineBounds(now - 7 * kDaySeconds, now + 1);
	case DeleteMinePreset::Month:
		return DeleteMineBounds(now - 30 * kDaySeconds, now + 1);
	case DeleteMinePreset::Custom: return std::nullopt;
	}
	return std::nullopt;
}

[[nodiscard]] inline std::optional<DeleteMineRange> DeleteMineCustomRange(
		QDate from,
		QDate through,
		const QTimeZone &zone) {
	const auto start = from.startOfDay(zone);
	const auto end = through.addDays(1).startOfDay(zone);
	return start.isValid() && through.isValid() && end.isValid()
		? DeleteMineBounds(start.toSecsSinceEpoch(), end.toSecsSinceEpoch())
		: std::nullopt;
}

[[nodiscard]] inline std::array<std::vector<int>, 2> SplitDeleteMineBatch(
		const std::vector<int> &ids) {
	const auto middle = ids.begin() + (ids.size() / 2);
	return {
		std::vector<int>(ids.begin(), middle),
		std::vector<int>(middle, ids.end()),
	};
}

[[nodiscard]] inline std::vector<std::vector<int>> DeleteMineBatches(
		const std::vector<int> &ids) {
	auto batches = std::vector<std::vector<int>>();
	for (auto first = ids.begin(); first != ids.end();) {
		const auto count = std::min<std::ptrdiff_t>(
			ids.end() - first, kDeleteMineBatchSize);
		batches.emplace_back(first, first + count);
		first += count;
	}
	return batches;
}

} // namespace Purple
