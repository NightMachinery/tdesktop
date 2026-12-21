#include "purple/purple_notice_state.h"

#include <cstdio>

int main() {
	using namespace Purple::ModalNotices;
	const auto S = [](const char16_t *text) { return QString::fromUtf16(text); };
	auto checks = 0;
	auto failures = 0;
	const auto check = [&](bool passed, const char *label) {
		++checks;
		if (!passed) {
			++failures;
			std::printf("FAIL %s\n", label);
		}
	};
	const auto keys = [](const std::vector<NoticeListEntry> &list) {
		auto result = QStringList();
		for (const auto &entry : list) {
			result.push_back(entry.key);
		}
		return result.join(u',');
	};

	const auto empty = ParseConfigListValue(S(u"[]"));
	check(empty && empty->empty(), "empty list parses");
	const auto spaced = ParseConfigListValue(S(u" [ 1 , 2_000 ,\n +3, ] "));
	check(spaced && keys(*spaced) == S(u"1,2000,3"), "numbers, underscores, plus and trailing comma");
	check(spaced && spaced->at(1).rawId == 2000, "numeric member keeps its id");
	const auto strings = ParseConfigListValue(S(uR"(["a, b", 'c', "d\"e"])"));
	check(strings && keys(*strings) == S(uR"(a, b,c,d"e)"), "quoted members with commas and escapes");
	check(strings && strings->front().rawId == 0, "string member has no id");
	check(!ParseConfigListValue(S(u"42")), "scalar refused");
	check(!ParseConfigListValue(S(u"[[1], 2]")), "nested list refused");
	check(!ParseConfigListValue(S(u"[1, , 2]")), "empty middle member refused");
	check(!ParseConfigListValue(S(u"[1 # comment\n]")), "comment refused");
	check(!ParseConfigListValue(S(u"[abc]")), "bare word refused");
	check(!ParseConfigListValue(S(u"[\"open]")), "unclosed quote refused");
	check(!ParseConfigListValue(S(u"[\"a\" \"b\"]")), "two strings without a comma refused");

	const auto diff = DiffConfigLists(S(u"[1, 2, 3, 4]"), S(u"[1, 3, 4, 5, 6]"));
	check(diff && keys(diff->added) == S(u"5,6"), "added members in order");
	check(diff && keys(diff->removed) == S(u"2"), "removed member");
	check(diff && diff->unchanged == 3, "unchanged count");
	check(diff && !diff->reordered, "kept order is not a reorder");

	const auto moved = DiffConfigLists(S(u"[1, 2, 3]"), S(u"[3, 1, 2]"));
	check(moved && moved->added.empty() && moved->removed.empty() && moved->reordered,
		"pure reorder");

	const auto dup = DiffConfigLists(S(u"[7, 7, 8]"), S(u"[7, 8]"));
	check(dup && keys(dup->removed) == S(u"7") && dup->unchanged == 2, "duplicate removal counted");

	const auto added = DiffConfigLists(std::nullopt, S(u"[9]"));
	check(added && keys(added->added) == S(u"9") && added->unchanged == 0, "missing before is empty");
	const auto cleared = DiffConfigLists(S(u"[9]"), std::nullopt);
	check(cleared && keys(cleared->removed) == S(u"9"), "missing after is empty");
	check(!DiffConfigLists(S(u"true"), S(u"[1]")), "scalar to list falls back");
	check(!DiffConfigLists(std::nullopt, std::nullopt), "both missing falls back");

	const auto formatting = DiffConfigLists(S(u"[1,2]"), S(u"[ 1, 2_0 ]"));
	check(formatting && keys(formatting->added) == S(u"20"), "different numbers differ");
	const auto same = DiffConfigLists(S(u"[1_000]"), S(u"[1000]"));
	check(same && same->added.empty() && same->removed.empty() && !same->reordered,
		"same id written differently is unchanged");

	std::printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
