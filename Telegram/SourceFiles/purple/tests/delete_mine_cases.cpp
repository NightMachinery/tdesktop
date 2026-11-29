#include "purple/purple_delete_mine_plan.h"

#include <cstdio>
#include <numeric>

int main() {
	using namespace Purple;
	auto checks = 0;
	auto failures = 0;
	const auto check = [&](bool passed, const char *label) {
		++checks;
		if (!passed) {
			++failures;
			std::printf("FAIL %s\n", label);
		}
	};

	constexpr auto kNow = 1795881600;
	constexpr auto kDay = 86400;
	const auto all = DeleteMinePresetRange(DeleteMinePreset::All, kNow).value();
	check(all.all(), "All time uses neither date limit");
	for (const auto &[preset, days] : std::array{
			std::pair(DeleteMinePreset::Day, 1),
			std::pair(DeleteMinePreset::Week, 7),
			std::pair(DeleteMinePreset::Month, 30),
		}) {
		const auto range = DeleteMinePresetRange(preset, kNow).value();
		check(range.contains(kNow), "current second included");
		check(!range.contains(kNow + 1), "next second excluded");
		check(range.contains(kNow - days * kDay), "first second included");
		check(!range.contains(kNow - days * kDay - 1), "preceding second excluded");
	}

	const auto zone = QTimeZone("Europe/Berlin");
	const auto spring = QDate(2026, 3, 29);
	const auto autumn = QDate(2026, 10, 25);
	const auto start = int(spring.startOfDay(zone).toSecsSinceEpoch());
	const auto end = int(spring.addDays(1).startOfDay(zone).toSecsSinceEpoch());
	const auto day = DeleteMineCustomRange(spring, spring, zone).value();
	check(day.contains(start) && !day.contains(start - 1), "local midnight begins range");
	check(day.contains(end - 1) && !day.contains(end), "next local midnight ends range");
	check(day.before - day.after - 1 == 23 * 3600, "spring day is 23 hours");
	const auto fallback = DeleteMineCustomRange(autumn, autumn, zone).value();
	check(fallback.before - fallback.after - 1 == 25 * 3600, "autumn day is 25 hours");
	check(!DeleteMineCustomRange(autumn, spring, zone), "date order is validated");
	check(!DeleteMineCustomRange({}, spring, zone), "invalid date is rejected");
	check(!DeleteMineCustomRange(QDate(2039, 1, 1), QDate(2039, 1, 1), zone),
		"unrepresentable MTProto time is rejected");

	check(ChooseDeleteMinePath(false, true, all) == DeleteMinePath::GroupBatch,
		"basic group admin uses revoking batches");
	check(ChooseDeleteMinePath(false, false, day) == DeleteMinePath::GroupBatch,
		"basic group member uses revoking batches");
	check(ChooseDeleteMinePath(true, true, all) == DeleteMinePath::ChannelAdmin,
		"all-time supergroup admin uses participant history");
	check(ChooseDeleteMinePath(true, true, day) == DeleteMinePath::ChannelBatch,
		"date-limited supergroup admin uses batches");
	check(ChooseDeleteMinePath(true, false, all) == DeleteMinePath::ChannelBatch,
		"supergroup member uses batches");
	check(ChooseDeleteMinePath(true, true, all, DeleteMineRules().unfiltered())
		== DeleteMinePath::ChannelBatch, "default pin protection forces the batch path");
	const auto any = DeleteMineRules{ .keepPinned = false };
	check(ChooseDeleteMinePath(true, true, all, any.unfiltered())
		== DeleteMinePath::ChannelAdmin, "unfiltered all-time scope permits the admin path");
	const auto text = DeleteMineBit(DeleteMineKind::Text);
	const auto photo = DeleteMineBit(DeleteMineKind::Photo);
	const auto voice = DeleteMineBit(DeleteMineKind::Voice);
	const auto channel = DeleteMineBit(DeleteMineOrigin::Channel);
	const auto person = DeleteMineBit(DeleteMineOrigin::Person);
	const auto match = [&](bool a, bool b, bool c, bool d) {
		return DeleteMineMatches({
			.content = photo | voice,
			.origin = channel | person,
			.caption = DeleteMineCaption::Without,
			.replies = DeleteMineReplies::OnlyNonReplies,
		}, {
			.content = a ? photo : text,
			.origin = b ? DeleteMineOrigin::Channel : DeleteMineOrigin::Group,
			.media = a,
			.caption = c,
			.reply = d,
		});
	};
	for (const auto content : { false, true }) {
		for (const auto origin : { false, true }) {
			for (const auto caption : { false, true }) {
				for (const auto reply : { false, true }) {
					check(match(content, origin, caption, reply)
						== (content && origin && !caption && !reply),
						"the facets compose with AND");
				}
			}
		}
	}
	check(DeleteMineMatches({ .content = photo | voice, .origin = channel | person }, {
		.content = voice, .origin = DeleteMineOrigin::Person, .media = true,
	}), "content and origin choices use OR within their facet");
	check(!DeleteMineMatches({}, { .content = text, .pinned = true }),
		"default rules protect pinned messages");
	check(DeleteMineMatches(any, { .content = text, .pinned = true }),
		"explicitly disabling pin protection includes pinned matches");
	check(!DeleteMineMatches({ .caption = DeleteMineCaption::Without }, { .content = text }),
		"caption-only selection requires media");
	check(DeleteMineMatches({ .content = text | photo, .caption = DeleteMineCaption::Without },
		{ .content = text }), "explicit text choice remains while caption filters media");
	const auto albumRule = DeleteMineRules{
		.content = photo,
		.caption = DeleteMineCaption::With,
	};
	check(DeleteMineMatches(albumRule, { .content = photo, .media = true, .caption = true })
		&& !DeleteMineMatches(albumRule, { .content = photo, .media = true }),
		"an album can contribute one matching item while keeping its sibling");
	check(DeleteMineClassifyOrigin(false, DeleteMineForwardPeer::Unknown, false)
		== DeleteMineOrigin::Written, "no forward header means written by me");
	check(DeleteMineClassifyOrigin(true, DeleteMineForwardPeer::User, false)
		== DeleteMineOrigin::Person, "a known user or bot is a person forward");
	check(DeleteMineClassifyOrigin(true, DeleteMineForwardPeer::Unknown, true)
		== DeleteMineOrigin::Person, "a name-only forward is a person forward");
	check(DeleteMineClassifyOrigin(true, DeleteMineForwardPeer::Broadcast, false)
		== DeleteMineOrigin::Channel, "a broadcast channel has its own origin");
	check(DeleteMineClassifyOrigin(true, DeleteMineForwardPeer::Group, false)
		== DeleteMineOrigin::Group, "both basic groups and supergroups are group forwards");
	check(DeleteMineClassifyOrigin(true, DeleteMineForwardPeer::Unknown, false)
		== DeleteMineOrigin::Unknown, "unknown sources are not guessed");
	check(DeleteMineServerKind(photo) == DeleteMineKind::Photo
		&& DeleteMineServerKind(voice) == DeleteMineKind::Voice,
		"one supported kind can use a Telegram search filter");
	check(!DeleteMineServerKind(photo | voice) && !DeleteMineServerKind(text)
		&& !DeleteMineServerKind(DeleteMineBit(DeleteMineKind::Sticker))
		&& !DeleteMineServerKind(0), "mixed and unsupported kinds use local classification");
	const auto rejected = QStringLiteral("INPUT_FILTER_INVALID");
	check(RetryDeleteMineLocally(photo, false, rejected)
		&& !RetryDeleteMineLocally(photo, true, rejected),
		"a rejected optimization falls back to local classification once");
	check(!RetryDeleteMineLocally(photo | voice, false, rejected)
		&& !RetryDeleteMineLocally(photo, false, QStringLiteral("CHAT_ADMIN_REQUIRED")),
		"local-only searches and other server failures retain their normal result");

	auto ids = std::vector<int>(201);
	std::iota(ids.begin(), ids.end(), 1);
	const auto batches = DeleteMineBatches(ids);
	check(batches.size() == 3, "201 IDs produce three batches");
	check(batches[0].size() == 100 && batches[1].size() == 100 && batches[2].size() == 1,
		"request batches follow the 100-ID limit");
	check(batches[0].front() == 1 && batches[1].front() == 101 && batches[2].front() == 201,
		"batches cover the original order");
	check(DeleteMineBatches({}).empty(), "empty page produces no writes");
	const auto halves = SplitDeleteMineBatch({ 1, 2, 3, 4, 5 });
	check(halves[0] == std::vector<int>{ 1, 2 } && halves[1] == std::vector<int>{ 3, 4, 5 },
		"failed request splits into two disjoint retries");
	constexpr auto kLongWait = qint64(std::numeric_limits<int>::max()) + 1000;
	check(DeleteMineTimerSlice(kLongWait) == std::numeric_limits<int>::max(),
		"long flood waits fit the timer's supported interval");
	check(DeleteMineTimerSlice(4000) == 4000, "ordinary flood waits keep their interval");
	check(DeleteMineTimerSlice(-1) == 0, "overdue timers can resume the request");

	std::printf("DELETE_MINE_CHECKS=%d FAILURES=%d\n", checks, failures);
	return failures ? 1 : 0;
}
