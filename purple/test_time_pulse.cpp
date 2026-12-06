#include "purple/purple_time_pulse_clock.h"

#include <iostream>

namespace {

using Purple::TimePulse::Clock;

int Checks = 0;
int Failures = 0;

void Check(bool passed, const char *what) {
	++Checks;
	if (!passed) {
		++Failures;
		std::cerr << "FAIL: " << what << '\n';
	}
}

} // namespace

int main() {
	const auto timing = Clock::Timing{ .interval = 10, .idleAfter = 6, .resetAfter = 20 };
	auto clock = Clock();
	const auto sample = [&](int now, int input, bool visible = true) {
		return clock.sample(timing, now, input, visible);
	};

	Check(!sample(0, 0), "first sample starts counting");
	Check(!sample(6, 0), "quiet reaches idle exactly");
	Check(clock.elapsed() == 6, "quiet is clipped at the input deadline");
	Check(!sample(10, 0), "idle does not finish the interval");
	Check(!sample(14, 11), "short break resumes from the new input");
	Check(sample(15, 11) == 1, "first interval is numbered one");
	Check(!sample(16, 16), "the previous pulse is not repeated");
	Check(!sample(19, 16, false), "cover or lock suppresses output");
	Check(clock.elapsed() == 14, "active time stops at the protection edge");
	Check(!sample(24, 24, false), "input behind cover counts for nothing");
	Check(!sample(25, 24), "uncover resumes only from visibility");
	Check(clock.elapsed() == 14, "cover adds no elapsed time");
	Check(sample(31, 30) == 2, "second interval is numbered two");

	Check(!sample(33, 30, false), "focus loss pauses the clock");
	Check(!sample(53, 53, false), "long break has no pulse");
	Check(clock.elapsed() == 0, "break at reset threshold clears the cycle");
	Check(!sample(54, 53), "focus restoration is not a pulse");
	Check(!sample(60, 59), "partial new interval");
	Check(sample(64, 59) == 1, "cycle starts at one after a long break");

	clock = Clock();
	Check(!sample(0, 0), "new session");
	Check(!sample(29, 28), "idle gap between ticks resets before input resumes");
	Check(clock.elapsed() == 1, "input after idle counts from its own stamp");

	clock = Clock();
	Check(!sample(0, 0) && !sample(5, 5), "activity starts");
	Check(!sample(12, 5), "crossing before a delayed idle sample is missed");
	Check(clock.elapsed() == 11, "delayed idle still credits time until the deadline");
	Check(!sample(13, 13), "resume never replays the missed pulse");
	Check(!sample(19, 18), "does not pulse before the next crossing");
	Check(sample(22, 21) == 2, "normal cadence after the missed interval");

	clock = Clock();
	Check(!sample(0, 0) && !sample(5, 5), "start while visible");
	Check(!sample(10, 5, false), "crossing at a hide event is suppressed");
	Check(!sample(11, 11), "the hidden crossing is never replayed");
	Check(!clock.sample({ .interval = 1, .idleAfter = 6, .resetAfter = 20 }, 12, 12, true),
		"timing edits start a fresh session");
	Check(clock.elapsed() == 0, "timing reset has no carried elapsed time");

	clock = Clock();
	const auto activeIntervals = Clock::Timing{ .interval = 300, .idleAfter = 60, .resetAfter = 300 };
	auto intervals = 0;
	for (auto t = 0; t <= 3600; t += 15) {
		if (const auto pulse = clock.sample(activeIntervals, t, t, true)) {
			++intervals;
			Check(*pulse == std::uint64_t(intervals) && t == 300 * intervals,
				"each interval fires on schedule through two cycles");
		}
	}
	Check(intervals == 12, "two half-hour cycles each contain six pulses");

	using Purple::TimePulse::OpacityAt;
	Check(OpacityAt(0, false) == 0. && OpacityAt(370, false) == 1.
		&& OpacityAt(740, false) == 0. && OpacityAt(1110, false) == 1.,
		"breathing returns to zero between peaks");
	Check(OpacityAt(300, false) < 1. && OpacityAt(300, false, .20) == 1.
		&& OpacityAt(440, false, .20) == 1. && OpacityAt(740, false, .20) == 0.,
		"bold holds the peak inside each original breath");
	Check(OpacityAt(260, false, .20) < 1. && OpacityAt(260, false, .32) == 1.,
		"intense holds the peak longer");
	Check(OpacityAt(80, true, .32) == .5 && OpacityAt(820, true, .32) == .5,
		"reduced motion uses the same single tint envelope");
	Check(OpacityAt(0, true) == 0. && OpacityAt(80, true) == .5,
		"reduced motion fades in once");
	Check(OpacityAt(370, true) == 1. && OpacityAt(650, true) == 1.,
		"reduced motion holds a static tint");
	Check(OpacityAt(820, true) == .5 && OpacityAt(960, true) == 0.,
		"reduced motion fades out once");

	std::cout << (Checks - Failures) << '/' << Checks << " time-pulse checks passed\n";
	return Failures ? 1 : 0;
}
