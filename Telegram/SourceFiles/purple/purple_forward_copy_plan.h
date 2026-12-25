#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Splits a restricted forward into sends and places the sender's name in them.
// Android's PurpleForwardCopyPlan states the same rules.
namespace Purple::ForwardCopyPlan {

enum class Kind {
	Unsupported, // Polls, payments, disappearing media and the like.
	Text,
	Caption, // Media with room for a caption.
	Bare, // Stickers, round videos and contacts, which carry no text.
	Rich, // A formatted article.
};

// What stands between the name and the text.
inline constexpr auto kNameEnd = ":\n";
inline constexpr auto kNameEndLength = 2;

struct Item {
	Kind kind = Kind::Unsupported;
	int textLength = 0;
};

// One message, or one album, to send.
struct Unit {
	bool nameBefore = false; // The name goes in a message before the rest.
	int nameAt = -1; // The item whose text starts with the name.
	std::vector<bool> textAfter; // Texts that follow in their own messages.
	std::vector<bool> dropped; // Items that cannot be sent.
};

// The first index of each run that is sent together. Only media with captions
// form albums; a group id of zero stands alone.
[[nodiscard]] inline std::vector<int> Starts(
		const std::vector<std::uint64_t> &groups,
		const std::vector<Kind> &kinds) {
	auto result = std::vector<int>();
	for (auto i = std::size_t(0); i != groups.size(); ++i) {
		const auto joins = i > 0
			&& groups[i] != 0
			&& groups[i] == groups[i - 1]
			&& kinds[i] == Kind::Caption
			&& kinds[i - 1] == Kind::Caption;
		if (!joins) {
			result.push_back(int(i));
		}
	}
	return result;
}

// Places the name (length zero for none) and the texts of one unit. Extras
// says whether a unit may take more messages than it has items; it may not
// where each message costs Stars or slow mode applies.
[[nodiscard]] inline Unit Place(
		const std::vector<Item> &items,
		int nameLength,
		int textLimit,
		int captionLimit,
		bool extras) {
	auto unit = Unit();
	const auto count = int(items.size());
	unit.textAfter.resize(count);
	unit.dropped.resize(count);
	auto first = -1;
	auto captioned = -1;
	for (auto i = 0; i != count; ++i) {
		const auto &item = items[i];
		if (item.kind == Kind::Unsupported) {
			unit.dropped[i] = true;
			continue;
		}
		if (item.kind == Kind::Caption && item.textLength > captionLimit) {
			unit.textAfter[i] = extras;
			unit.dropped[i] = !extras;
			if (!extras) {
				continue;
			}
		}
		if (first < 0) {
			first = i;
		}
		if (captioned < 0 && item.textLength > 0 && !unit.textAfter[i]) {
			captioned = i;
		}
	}
	if (nameLength <= 0 || first < 0) {
		return unit;
	}
	// An album shows its caption under the whole album only when a single item
	// has one, so the name joins the caption that is already there.
	const auto holder = (captioned >= 0) ? captioned : first;
	const auto &item = items[holder];
	const auto used = unit.textAfter[holder] ? 0 : item.textLength;
	const auto needed = nameLength + kNameEndLength + used;
	const auto fits = item.kind == Kind::Rich
		|| (item.kind == Kind::Text && needed <= textLimit)
		|| (item.kind == Kind::Caption && needed <= captionLimit);
	if (fits) {
		unit.nameAt = holder;
	} else {
		unit.nameBefore = extras;
	}
	return unit;
}

} // namespace Purple::ForwardCopyPlan
