#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QTimeZone>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

enum class DeleteMineKind {
	Text,
	Photo,
	Video,
	Round,
	Voice,
	Music,
	File,
	Gif,
	Sticker,
	Poll,
	Location,
	Contact,
	Link,
};

enum class DeleteMineOrigin {
	Written,
	Channel,
	Person,
	Group,
	Unknown,
};

enum class DeleteMineForwardPeer {
	User,
	Broadcast,
	Group,
	Unknown,
};

enum class DeleteMineCaption {
	Any,
	With,
	Without,
};

enum class DeleteMineReplies {
	Any,
	OnlyReplies,
	OnlyNonReplies,
};

template <typename Type>
[[nodiscard]] constexpr std::uint32_t DeleteMineBit(Type value) {
	return std::uint32_t(1) << int(value);
}

struct DeleteMineRules {
	std::uint32_t content = 0;
	std::uint32_t origin = 0;
	DeleteMineCaption caption = DeleteMineCaption::Any;
	DeleteMineReplies replies = DeleteMineReplies::Any;
	bool keepPinned = true;

	[[nodiscard]] bool unfiltered() const {
		return !content && !origin && caption == DeleteMineCaption::Any
			&& replies == DeleteMineReplies::Any && !keepPinned;
	}
};

struct DeleteMineTraits {
	std::uint32_t content = 0;
	DeleteMineOrigin origin = DeleteMineOrigin::Written;
	bool media = false;
	bool caption = false;
	bool reply = false;
	bool pinned = false;
};

[[nodiscard]] constexpr DeleteMineOrigin DeleteMineClassifyOrigin(
		bool forwarded,
		DeleteMineForwardPeer peer,
		bool hiddenName) {
	if (!forwarded) {
		return DeleteMineOrigin::Written;
	}
	switch (peer) {
	case DeleteMineForwardPeer::User: return DeleteMineOrigin::Person;
	case DeleteMineForwardPeer::Broadcast: return DeleteMineOrigin::Channel;
	case DeleteMineForwardPeer::Group: return DeleteMineOrigin::Group;
	case DeleteMineForwardPeer::Unknown:
		return hiddenName ? DeleteMineOrigin::Person : DeleteMineOrigin::Unknown;
	}
	return DeleteMineOrigin::Unknown;
}

[[nodiscard]] inline bool DeleteMineMatches(
		const DeleteMineRules &rules,
		const DeleteMineTraits &item) {
	const auto explicitContent = (rules.content & item.content) != 0;
	const auto captionMatches = (rules.caption == DeleteMineCaption::Any)
		|| (item.media
			? (item.caption == (rules.caption == DeleteMineCaption::With))
			: explicitContent);
	return (!rules.content || explicitContent)
		&& (!rules.origin || (rules.origin & DeleteMineBit(item.origin)))
		&& captionMatches
		&& (rules.replies == DeleteMineReplies::Any
			|| (item.reply == (rules.replies == DeleteMineReplies::OnlyReplies)))
		&& (!rules.keepPinned || !item.pinned);
}

[[nodiscard]] inline std::optional<DeleteMineKind> DeleteMineServerKind(
		std::uint32_t content) {
	for (const auto kind : { DeleteMineKind::Photo, DeleteMineKind::Video,
			DeleteMineKind::Round, DeleteMineKind::Voice, DeleteMineKind::Music,
			DeleteMineKind::File, DeleteMineKind::Gif, DeleteMineKind::Link }) {
		if (content == DeleteMineBit(kind)) {
			return kind;
		}
	}
	return std::nullopt;
}

[[nodiscard]] inline bool RetryDeleteMineLocally(
		std::uint32_t content,
		bool alreadyLocal,
		const QString &error) {
	return !alreadyLocal && DeleteMineServerKind(content).has_value()
		&& error == QLatin1String("INPUT_FILTER_INVALID");
}

inline constexpr auto kDeleteMineBatchSize = 100;

[[nodiscard]] inline int DeleteMineTimerSlice(qint64 remaining) {
	return int(std::clamp<qint64>(
		remaining, 0, std::numeric_limits<int>::max()));
}

[[nodiscard]] inline DeleteMinePath ChooseDeleteMinePath(
		bool supergroup,
		bool canDeleteOthers,
		DeleteMineRange range,
		bool unfiltered = true) {
	return !supergroup
		? DeleteMinePath::GroupBatch
		: (canDeleteOthers && range.all() && unfiltered)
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
