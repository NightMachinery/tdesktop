/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_search_pins_rules.h"

#include <cstdio>

namespace {

int gChecks = 0;
int gFailures = 0;

void Expect(bool ok, const char *what, int line) {
	++gChecks;
	if (!ok) {
		++gFailures;
		std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
	}
}

#define EXPECT(cond, what) Expect(bool(cond), (what), __LINE__)

} // namespace

int main() {
	using namespace Purple;
	using Ids = std::vector<int>;

	EXPECT(WithSearchPin(Ids{}, 1, true) == Ids({ 1 }), "first pin");
	EXPECT(WithSearchPin(Ids{ 2, 1 }, 3, true) == Ids({ 2, 1, 3 }),
		"a new pin goes last");
	EXPECT(WithSearchPin(Ids{ 2, 1 }, 1, true) == Ids({ 2, 1 }),
		"pinning twice changes nothing");
	EXPECT(WithSearchPin(Ids{ 2, 1, 3 }, 1, false) == Ids({ 2, 3 }),
		"unpinning keeps the order");
	EXPECT(WithSearchPin(Ids{ 2 }, 1, false) == Ids({ 2 }),
		"unpinning a stranger changes nothing");

	EXPECT(PickedSearchPins(Ids{ 1, 2, 3 }, Ids{ 1, 2, 3 }, Ids{ 3, 1 })
		== Ids({ 1, 3 }), "the picker keeps the pinned order");
	EXPECT(PickedSearchPins(Ids{ 1, 9, 2 }, Ids{ 1, 2 }, Ids{ 2, 5 })
		== Ids({ 9, 2, 5 }), "somebody unknown here stays pinned");
	EXPECT(PickedSearchPins(Ids{ 1, 4 }, Ids{ 1 }, Ids{ 1 })
		== Ids({ 1, 4 }), "a pin made while the picker was open stays");
	EXPECT(PickedSearchPins(Ids{ 1 }, Ids{ 1 }, Ids{}).empty(),
		"everybody unchecked");

	EXPECT(SearchPinsFirst(Ids{ 3, 1 }, Ids{ 1, 2, 3, 4 })
		== Ids({ 3, 1, 2, 4 }), "pins first, nobody twice");
	EXPECT(SearchPinsFirst(Ids{}, Ids{ 1, 2 }) == Ids({ 1, 2 }),
		"no pins leaves the row alone");
	EXPECT(SearchPinsFirst(Ids{ 3 }, Ids{}) == Ids({ 3 }),
		"pins alone");

	std::printf("search pins: %d checks, %d failures\n", gChecks, gFailures);
	return gFailures ? 1 : 0;
}
