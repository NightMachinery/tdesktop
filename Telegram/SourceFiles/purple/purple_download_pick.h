#pragma once

#include <algorithm>
#include <optional>

namespace Purple {

// WHY: Telegram allows some hundred song cover requests and then answers with
// a wait of up to an hour. A waiting request keeps its slot of the session,
// and a session starts with four of them, so covers must leave some free.
constexpr auto kMaxCoversInFlight = 3;

template <typename Tasks, typename IsCover, typename InFlight>
[[nodiscard]] int CoversInFlight(
		const Tasks &tasks,
		IsCover isCover,
		InFlight inFlight) {
	return int(std::count_if(begin(tasks), end(tasks), [&](const auto &entry) {
		return isCover(entry) && inFlight(entry);
	}));
}

// The first ready task that is not a cover, or end(tasks). The order is that
// of the stock queue: sorted by priority, and with parts in flight a positive
// top priority is served alone. That top is taken without the covers, which
// would hold back everything below them for as long as they wait.
template <typename Tasks, typename IsCover, typename Ready>
[[nodiscard]] auto PickWithoutCovers(
		const Tasks &tasks,
		bool onlyHighestPriority,
		IsCover isCover,
		Ready ready) {
	auto highest = std::optional<int>();
	for (auto i = begin(tasks); i != end(tasks); ++i) {
		if (isCover(*i)) {
			continue;
		} else if (!highest) {
			highest = i->priority;
		} else if (onlyHighestPriority
			&& *highest > 0
			&& i->priority != *highest) {
			break;
		}
		if (ready(*i)) {
			return i;
		}
	}
	return end(tasks);
}

} // namespace Purple
