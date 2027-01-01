/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <algorithm>
#include <vector>

namespace Purple {

// A new pin goes after the ones already there, so pinning never reorders them.
template <typename Id>
[[nodiscard]] std::vector<Id> WithSearchPin(
		std::vector<Id> pins,
		Id id,
		bool pinned) {
	const auto i = std::find(pins.begin(), pins.end(), id);
	if (pinned && i == pins.end()) {
		pins.push_back(id);
	} else if (!pinned && i != pins.end()) {
		pins.erase(i);
	}
	return pins;
}

// What the picker leaves: everyone it offered and who is still checked keeps
// their place, somebody it could not offer (not loaded on this device) stays,
// and new people follow in the order they were checked.
template <typename Id>
[[nodiscard]] std::vector<Id> PickedSearchPins(
		std::vector<Id> pins,
		const std::vector<Id> &offered,
		const std::vector<Id> &checked) {
	const auto has = [](const std::vector<Id> &list, Id id) {
		return std::find(list.begin(), list.end(), id) != list.end();
	};
	pins.erase(std::remove_if(pins.begin(), pins.end(), [&](Id id) {
		return has(offered, id) && !has(checked, id);
	}), pins.end());
	for (const auto id : checked) {
		if (!has(pins, id)) {
			pins.push_back(id);
		}
	}
	return pins;
}

// Pins first, then the rest of the frequent contacts without repeats.
template <typename Value>
[[nodiscard]] std::vector<Value> SearchPinsFirst(
		std::vector<Value> pins,
		const std::vector<Value> &frequent) {
	const auto count = pins.size();
	for (const auto &value : frequent) {
		const auto end = pins.begin() + count;
		if (std::find(pins.begin(), end, value) == end) {
			pins.push_back(value);
		}
	}
	return pins;
}

} // namespace Purple
