#include "purple/purple_forward_copy_plan.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace Purple::ForwardCopyPlan;

auto Checks = 0;
auto Failures = 0;

void Check(bool ok, const std::string &what) {
	++Checks;
	if (!ok) {
		++Failures;
		std::cerr << "FAIL: " << what << "\n";
	}
}

// "Ali" with its ":\n" takes five characters; texts hold 40, captions 20.
constexpr auto kAli = 3;

Unit Free(std::vector<Item> items, int name = kAli) {
	return Place(items, name, 40, 20, true);
}

Unit Strict(std::vector<Item> items, int name = kAli) {
	return Place(items, name, 40, 20, false);
}

void TestStarts() {
	using K = Kind;
	Check(Starts({ 0, 0, 0 }, { K::Text, K::Text, K::Caption })
		== std::vector<int>{ 0, 1, 2 }, "no groups");
	Check(Starts({ 7, 7, 0, 7 }, { K::Caption, K::Caption, K::Text, K::Caption })
		== std::vector<int>{ 0, 2, 3 }, "a group broken by text");
	Check(Starts({ 7, 7, 8, 8 }, { K::Caption, K::Caption, K::Caption, K::Caption })
		== std::vector<int>{ 0, 2 }, "two albums");
	Check(Starts({ 7, 7 }, { K::Unsupported, K::Caption })
		== std::vector<int>{ 0, 1 }, "an unsupported neighbour does not join");
	Check(Starts({}, {}).empty(), "empty selection");
}

void TestText() {
	auto unit = Free({ { Kind::Text, 35 } });
	Check(unit.nameAt == 0 && !unit.nameBefore, "text at the limit keeps the name inline");
	unit = Free({ { Kind::Text, 36 } });
	Check(unit.nameAt == -1 && unit.nameBefore, "a longer text sends the name first");
	Check(!unit.dropped[0] && !unit.textAfter[0], "the long text is still sent whole");
	unit = Strict({ { Kind::Text, 36 } });
	Check(unit.nameAt == -1 && !unit.nameBefore && !unit.dropped[0],
		"without extras the name is left out, not the text");
	unit = Free({ { Kind::Text, 10 } }, 0);
	Check(unit.nameAt == -1 && !unit.nameBefore, "hidden names add nothing");
}

void TestMedia() {
	auto unit = Free({ { Kind::Caption, 0 } });
	Check(unit.nameAt == 0 && !unit.textAfter[0], "bare media gets the name as its caption");
	unit = Free({ { Kind::Caption, 15 } });
	Check(unit.nameAt == 0, "caption at the limit");
	unit = Free({ { Kind::Caption, 16 } });
	Check(unit.nameAt == -1 && unit.nameBefore && !unit.textAfter[0],
		"a caption that fits only without the name");
	unit = Free({ { Kind::Caption, 21 } });
	Check(unit.nameAt == 0 && unit.textAfter[0] && !unit.nameBefore,
		"a caption over the limit follows as text");
	unit = Strict({ { Kind::Caption, 21 } });
	Check(unit.dropped[0] && unit.nameAt == -1 && !unit.nameBefore,
		"without extras an oversized caption drops the item");
	unit = Free({ { Kind::Bare, 0 } });
	Check(unit.nameBefore && unit.nameAt == -1, "a sticker is introduced by the name");
	unit = Strict({ { Kind::Bare, 0 } });
	Check(!unit.nameBefore && !unit.dropped[0], "without extras a sticker goes alone");
	unit = Free({ { Kind::Rich, 9000 } });
	Check(unit.nameAt == 0 && !unit.nameBefore, "an article takes the name as a block");
}

void TestAlbums() {
	auto unit = Free({ { Kind::Caption, 0 }, { Kind::Caption, 5 }, { Kind::Caption, 0 } });
	Check(unit.nameAt == 1, "the name joins the album's only caption");
	unit = Free({ { Kind::Caption, 0 }, { Kind::Caption, 0 } });
	Check(unit.nameAt == 0, "an album without a caption gets the name on its first item");
	unit = Free({ { Kind::Caption, 30 }, { Kind::Caption, 5 } });
	Check(unit.textAfter[0] && !unit.textAfter[1] && unit.nameAt == 1,
		"an oversized caption does not take the name");
	unit = Strict({ { Kind::Caption, 30 }, { Kind::Caption, 0 } });
	Check(unit.dropped[0] && !unit.dropped[1] && unit.nameAt == 1,
		"the rest of an album survives a dropped item");
	unit = Free({ { Kind::Unsupported, 0 } });
	Check(unit.dropped[0] && unit.nameAt == -1 && !unit.nameBefore,
		"nothing is said about an unsupported message");
}

} // namespace

int main() {
	TestStarts();
	TestText();
	TestMedia();
	TestAlbums();
	std::cout << Checks << " checks, " << Failures << " failures\n";
	return Failures ? 1 : 0;
}
