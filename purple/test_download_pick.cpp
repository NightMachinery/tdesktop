// Which download goes next while song covers wait for Telegram's limit.
#include "purple/purple_download_pick.h"

#include <cstdio>
#include <vector>

namespace {

struct Task {
	int id = 0;
	int priority = 0;
	bool cover = false;
	bool sent = false;
	bool ready = true;
};

auto Checks = 0;
auto Failures = 0;

void Check(bool passed, const char *what) {
	++Checks;
	if (!passed) {
		++Failures;
		std::printf("FAIL %s\n", what);
	}
}

const auto IsCover = [](const Task &task) { return task.cover; };
const auto Sent = [](const Task &task) { return task.sent; };
const auto Ready = [](const Task &task) { return task.ready; };

[[nodiscard]] int Pick(const std::vector<Task> &tasks, bool onlyHighest) {
	const auto i = Purple::PickWithoutCovers(
		tasks,
		onlyHighest,
		IsCover,
		Ready);
	return (i != end(tasks)) ? i->id : 0;
}

} // namespace

int main() {
	const auto waiting = [](int id, int priority) {
		return Task{ id, priority, true, true, false };
	};
	const auto cover = [](int id, int priority) {
		return Task{ id, priority, true };
	};
	const auto photo = [](int id, int priority, bool ready = true) {
		return Task{ id, priority, false, !ready, ready };
	};

	Check(Purple::CoversInFlight(std::vector<Task>(), IsCover, Sent) == 0,
		"no tasks");
	Check(Purple::CoversInFlight(
		std::vector{ waiting(1, 0), cover(2, 0), photo(3, 0, false) },
		IsCover,
		Sent) == 1, "only covers that were sent count");

	Check(Pick({}, true) == 0, "empty");
	Check(Pick({ waiting(1, 0), cover(2, 0) }, true) == 0,
		"covers wait for covers");
	Check(Pick({ waiting(1, 0), cover(2, 0), photo(3, 0) }, true) == 3,
		"photo behind covers");
	Check(Pick({ waiting(1, 2), cover(2, 2), photo(3, 0) }, true) == 3,
		"photo below covers of a higher priority");
	Check(Pick({ waiting(1, 2), photo(2, 1), photo(3, 0) }, true) == 2,
		"photos keep their order");
	Check(Pick({ photo(1, 2, false), cover(2, 1), photo(3, 0) }, true) == 0,
		"a playing file still holds back the rest");
	Check(Pick({ photo(1, 2, false), cover(2, 1), photo(3, 0) }, false) == 3,
		"nothing in flight serves any priority");
	Check(Pick({ photo(1, 0, false), photo(2, -1) }, true) == 2,
		"old generation is not held back");

	std::printf("%d checks, %d failures\n", Checks, Failures);
	return Failures ? 1 : 0;
}
