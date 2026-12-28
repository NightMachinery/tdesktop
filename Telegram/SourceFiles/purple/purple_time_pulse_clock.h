#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace Purple::TimePulse {

// One pulse: its breaths share the whole duration evenly, so a longer pulse
// swells more slowly instead of flashing more often.
struct Shape {
	std::int64_t duration = 0;
	int breaths = 1;
	double peakHold = 0.;
	bool reducedMotion = false;
};

[[nodiscard]] inline double OpacityAt(std::int64_t elapsed, const Shape &shape) {
	if (elapsed <= 0 || elapsed >= shape.duration) {
		return 0.;
	}
	if (shape.reducedMotion) {
		return std::clamp(std::min(elapsed / 160., (shape.duration - elapsed) / 280.), 0., 1.);
	}
	const auto position = double(elapsed) * shape.breaths / shape.duration;
	const auto phase = position - std::floor(position);
	const auto peakHold = shape.peakHold;
	if (peakHold == 0.) {
		return .5 - .5 * std::cos(2. * std::numbers::pi * phase);
	}
	const auto ramp = std::min(1., std::min(phase, 1. - phase) * 2. / (1. - peakHold));
	const auto breath = std::sin(std::numbers::pi * ramp / 2.);
	return breath * breath;
}

class Clock final {
public:
	using Milliseconds = std::int64_t;

	struct Timing {
		Milliseconds interval = 0;
		Milliseconds idleAfter = 0;
		Milliseconds resetAfter = 0;
		friend bool operator==(const Timing &, const Timing &) = default;
	};

	[[nodiscard]] Milliseconds elapsed() const { return _elapsed; }

	[[nodiscard]] std::optional<std::uint64_t> sample(
			Timing timing,
			Milliseconds now,
			Milliseconds lastInput,
			bool visible) {
		lastInput = std::min(lastInput, now);
		if (!_sampled || timing != _timing) {
			*this = Clock();
			_sampled = now;
			_timing = timing;
			_lastInput = lastInput;
			_visible = visible;
			if (!visible || now - lastInput >= timing.idleAfter) pause(now);
			return std::nullopt;
		}
		const auto from = *_sampled;
		_sampled = now;
		const auto previousInput = _lastInput;
		_lastInput = std::max(_lastInput, lastInput);
		const auto wasVisible = _visible;
		_visible = visible;
		if (!wasVisible) {
			pause(now);
			if (visible && now - _lastInput < timing.idleAfter) resume(now);
			return std::nullopt;
		}
		const auto priorDeadline = previousInput + timing.idleAfter;
		if (visible && _lastInput > previousInput && _lastInput >= priorDeadline) {
			credit(from, std::min(now, priorDeadline));
			pause(std::max(from, priorDeadline));
			const auto resumed = std::max(from, _lastInput);
			const auto deadline = _lastInput + timing.idleAfter;
			const auto pulse = credit(resumed, std::min(now, deadline));
			if (now < deadline) return pulse;
			pause(std::max(resumed, deadline));
			pause(now);
			return std::nullopt;
		}
		const auto deadline = (visible ? _lastInput : previousInput) + timing.idleAfter;
		const auto pulse = credit(from, std::min(now, deadline));
		if (visible && now < deadline) return pulse;
		pause(std::clamp(deadline, from, now));
		pause(now);
		return std::nullopt;
	}

private:
	void pause(Milliseconds at) {
		if (!_breakStarted) _breakStarted = at;
		if (at - *_breakStarted >= _timing.resetAfter) _elapsed = 0;
	}

	void resume(Milliseconds at) {
		if (_breakStarted) {
			pause(at);
			_breakStarted.reset();
		}
	}

	std::optional<std::uint64_t> credit(Milliseconds from, Milliseconds to) {
		if (from >= to) return std::nullopt;
		resume(from);
		const auto before = _elapsed / _timing.interval;
		_elapsed += to - from;
		const auto after = _elapsed / _timing.interval;
		return (before < after) ? std::optional(std::uint64_t(after)) : std::nullopt;
	}

	Timing _timing;
	std::optional<Milliseconds> _sampled;
	std::optional<Milliseconds> _breakStarted;
	Milliseconds _lastInput = 0;
	Milliseconds _elapsed = 0;
	bool _visible = false;
};

} // namespace Purple::TimePulse
