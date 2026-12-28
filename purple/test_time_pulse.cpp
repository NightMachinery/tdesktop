#include "purple/purple_time_pulse_clock.h"

#include <cmath>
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
	using Purple::TimePulse::Shape;
	const auto near = [](double value, double expected) {
		return std::abs(value - expected) < 1e-9;
	};
	const auto once = Shape{ .duration = 20000 };
	Check(OpacityAt(0, once) == 0. && near(OpacityAt(5000, once), .5)
		&& near(OpacityAt(10000, once), 1.) && near(OpacityAt(15000, once), .5)
		&& OpacityAt(20000, once) == 0. && OpacityAt(30000, once) == 0.,
		"one breath fills the whole duration");
	const auto thrice = Shape{ .duration = 21000, .breaths = 3 };
	Check(near(OpacityAt(3500, thrice), 1.) && near(OpacityAt(7000, thrice), 0.)
		&& near(OpacityAt(10500, thrice), 1.) && near(OpacityAt(17500, thrice), 1.)
		&& OpacityAt(21000, thrice) == 0.,
		"more breaths share the same duration");
	const auto bold = Shape{ .duration = 20000, .peakHold = .20 };
	const auto intense = Shape{ .duration = 20000, .peakHold = .32 };
	Check(near(OpacityAt(8000, bold), 1.) && near(OpacityAt(12000, bold), 1.)
		&& OpacityAt(7900, bold) < 1. && OpacityAt(12100, bold) < 1.,
		"bold holds the peak for a fifth of the breath");
	Check(OpacityAt(7000, bold) < 1. && near(OpacityAt(7000, intense), 1.),
		"intense holds the peak longer");
	auto still = intense;
	still.breaths = 3;
	still.reducedMotion = true;
	Check(OpacityAt(0, still) == 0. && OpacityAt(80, still) == .5,
		"reduced motion fades in once");
	Check(OpacityAt(160, still) == 1. && OpacityAt(6667, still) == 1.
		&& OpacityAt(19700, still) == 1.,
		"reduced motion holds a static tint for the whole pulse");
	Check(OpacityAt(19860, still) == .5 && OpacityAt(20000, still) == 0.,
		"reduced motion fades out once");
	const auto brief = Shape{ .duration = 200, .reducedMotion = true };
	Check(OpacityAt(100, brief) > 0. && OpacityAt(100, brief) < 1.,
		"a pulse shorter than its fades stays continuous");

	std::cout << (Checks - Failures) << '/' << Checks << " time-pulse checks passed\n";
	return Failures ? 1 : 0;
}
