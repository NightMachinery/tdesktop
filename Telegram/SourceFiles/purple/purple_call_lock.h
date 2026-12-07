/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <algorithm>
#include <cstdint>

namespace rpl {
class lifetime;
} // namespace rpl

namespace Purple {

template <typename State>
[[nodiscard]] bool PrivateCallCountsForAutoLock(State state) {
	return state == State::Established;
}

template <typename State>
[[nodiscard]] bool GroupCallCountsForAutoLock(State state) {
	return state == State::Joined || state == State::Connecting;
}

class CallAutoLockActivity {
public:
	[[nodiscard]] bool update(
			bool privateCall,
			bool groupCall,
			std::int64_t now) {
		const auto active = privateCall || groupCall;
		if (_active == active) {
			return false;
		}
		_active = active;
		if (!_active) {
			_lastCallEnd = now;
		}
		return true;
	}

	[[nodiscard]] bool active() const {
		return _active;
	}

	[[nodiscard]] std::int64_t lastActivity(std::int64_t lastInput) const {
		return std::max(lastInput, _lastCallEnd);
	}

private:
	bool _active = false;
	std::int64_t _lastCallEnd = 0;
};

void StartCallAutoLockActivity(rpl::lifetime &lifetime);
[[nodiscard]] const CallAutoLockActivity &AutoLockCallActivity();

} // namespace Purple
