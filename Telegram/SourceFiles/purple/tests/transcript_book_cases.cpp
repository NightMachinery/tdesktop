#include "purple/purple_transcript_book.h"

#include <cstdio>

int main() {
	using namespace Purple;
	const auto S = [](const char16_t *text) {
		return QString::fromUtf16(text);
	};
	auto checks = 0;
	auto failures = 0;
	const auto check = [&](bool passed, const char *label) {
		++checks;
		if (!passed) {
			++failures;
			std::printf("FAIL %s\n", label);
		}
	};
	const auto wide = std::uint64_t(0x0002'0000'0000'0001ULL) * 5 + 3;
	const auto first = TranscriptKey{ 7, wide, 101 };
	const auto second = TranscriptKey{ 7, 42, 102 };
	const auto other = TranscriptKey{ 8, 42, 102 };

	auto book = TranscriptBook();
	check(!book.find(first), "empty book finds nothing");
	check(!book.put(first, {}), "empty text is refused");
	const auto spoken = Transcript{
		.text = S(u"\u0633\u0644\u0627\u0645 world \U0001F642"),
		.units = { { 0, 4, 0, 350 }, { 5, 10, 400, 900 } },
		.local = true,
	};
	check(book.put(first, spoken), "new text changes the book");
	check(!book.put(first, spoken), "same text again changes nothing");
	const auto cloud = Transcript{ .text = S(u"Hello."), .cloudId = ~0ULL };
	check(book.put(second, cloud), "cloud text stored");
	check(!book.put(second, spoken), "local text never replaces cloud text");
	check(book.find(second)->text == S(u"Hello."), "cloud text kept");
	check(book.put(other, spoken) && !(*book.find(other) == cloud),
		"the same message id in another account is separate");
	check(book.put(other, cloud) && *book.find(other) == cloud,
		"cloud text replaces local text");

	const auto bytes = book.encode();
	const auto read = TranscriptBook::Decode(bytes);
	check(read && read->size() == 3, "all entries survive the file");
	check(read && read->find(first) && *read->find(first) == spoken,
		"text, word times and a wide peer id survive the file");
	check(read && read->find(second) && *read->find(second) == cloud,
		"cloud id survives the file");
	const auto none = TranscriptBook::Decode(TranscriptBook().encode());
	check(none && none->size() == 0, "an empty book is readable");

	auto accepted = 0;
	for (auto i = 0; i != int(bytes.size()); ++i) {
		accepted += TranscriptBook::Decode(bytes.left(i)) ? 1 : 0;
	}
	check(!accepted, "no truncated file is accepted");
	check(!TranscriptBook::Decode(bytes + 'x'), "trailing bytes are refused");
	auto damaged = bytes;
	damaged[0] = char(damaged[0] ^ 1);
	check(!TranscriptBook::Decode(damaged), "a foreign file is refused");

	check(book.remove(first) && !book.find(first), "remove deletes the text");
	check(!book.remove(first), "removing twice changes nothing");
	check(book.removeIf([](const TranscriptKey &key) {
		return key.user == 8;
	}) && !book.find(other) && book.find(second), "one account is removed alone");
	auto timed = spoken;
	timed.destroyAt = 1000;
	check(book.put(first, timed), "timed entry stored");
	check(!book.removeExpired(999), "nothing expires early");
	check(book.removeExpired(1000) && !book.find(first) && book.find(second),
		"only the expired entry is removed");

	std::printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
