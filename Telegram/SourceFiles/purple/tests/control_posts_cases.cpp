#include "purple/purple_control_posts.h"

#include <QtCore/QJsonDocument>
#include <cstdio>

namespace {

using namespace Purple;

int Checks = 0;
int Failures = 0;

void Check(bool passed, const char *description) {
	++Checks;
	if (!passed) {
		++Failures;
		std::fprintf(stderr, "%s\n", description);
	}
}

std::optional<ControlPostsArgs> Parse(const char *command, const char *arguments) {
	const auto parsed = ParseControlRequest(QByteArray("{\"v\":1,\"id\":1,\"cmd\":\"")
		+ command + "\",\"args\":" + arguments + "}");
	return parsed.request ? ParseControlPosts(*parsed.request) : std::nullopt;
}

void CheckPolicy() {
	const auto read = u"posts.list"_q;
	auto policy = ControlPolicy();
	auto target = ControlPostTarget{ .key = u"1/2"_q };
	Check(AuthorizeControlPosts(read, policy, target).code == u"automation-disabled"_q, "master defaults off");
	policy.enabled = true;
	policy.postChats[u"1/2"_q] = { .list = ControlPostList::Locked, .change = true };
	Check(AuthorizeControlPosts(read, policy, target).code == u"capability-off"_q, "posts default off");
	Check(AuthorizeControlCommand(u"posts.delete"_q, policy).code == u"capability-off"_q, "group gate without a target");
	Check(!ControlCommandNames(true).contains(read) && ControlCommandNames(false, true).contains(read),
		"hello advertises posts only when enabled");
	const auto open = ControlPostTarget{ .key = u"9/9"_q, .publicChannel = true };
	auto openChange = open;
	openChange.change = true;
	for (const auto group : { false, true }) {
		for (const auto locked : { false, true }) {
			policy.groups[kControlPostsGroup] = group;
			policy.locked = locked;
			Check(AuthorizeControlPosts(read, policy, open).code.isEmpty(), "anyone may read a public channel");
			Check(!AuthorizeControlPosts(u"posts.delete"_q, policy, openChange).code.isEmpty(), "but not change it");
			policy.enabled = false;
			Check(AuthorizeControlPosts(read, policy, open).code == u"automation-disabled"_q, "only with automation on");
			policy.enabled = true;
		}
	}
	policy.locked = false;
	const auto names = ControlCommandNames(false, false, true);
	Check(names.contains(read) && names.contains(u"posts.photo"_q)
		&& !names.contains(u"posts.chats"_q) && !names.contains(u"posts.delete"_q), "hello names the reading commands");
	Check(AuthorizeControlPosts(read, policy, { .key = u"3/2"_q }).code == u"not-allowed"_q,
		"the same chat in another account is not allowed");
	for (const auto list : { ControlPostList::Ask, ControlPostList::Unlocked, ControlPostList::Locked }) {
		for (auto mask = 0; mask != 16; ++mask) {
			const auto on = [&](int bit) { return (mask & (1 << bit)) != 0; };
			policy.locked = on(0);
			policy.postChats[u"1/2"_q] = { .list = list, .change = on(1) };
			target.change = on(2);
			target.approved = on(3);
			const auto expected = (policy.locked
				&& (list == ControlPostList::Unlocked
					|| (list == ControlPostList::Ask && !target.approved))) ? u"locked"_q
				: (target.change && !on(1)) ? u"read-only"_q
				: (list == ControlPostList::Ask && !target.approved) ? u"approval-needed"_q
				: QString();
			Check(AuthorizeControlPosts(target.change ? u"posts.delete"_q : read, policy, target).code == expected,
				"every list, lock, access and approval combination");
		}
	}
	policy.locked = false;
	auto result = ControlResult();
	DispatchControlRequest({ 1, read }, policy, {}, {},
		[&](ControlResult reply) { result = std::move(reply); });
	Check(result.code == u"unsupported"_q, "a missing adapter refuses");
	auto dispatched = 0;
	DispatchControlRequest({ 1, read }, policy, {}, {},
		[&](ControlResult reply) { result = std::move(reply); }, {}, {}, {},
		[&](const ControlRequest &, const ControlPolicy &, ControlReply reply) {
			++dispatched;
			reply({});
		});
	Check(dispatched == 1 && result.code.isEmpty(), "posts use their own adapter");
	Check(ControlSlowCommand(read) && ControlSlowCommand(u"message.send"_q) && !ControlSlowCommand(u"ping"_q),
		"posts may wait for an approval");
}

void CheckStorage() {
	Check(ControlPostChat().list == ControlPostList::Unlocked && !ControlPostChat().change,
		"a new chat is read-only while unlocked");
	const auto chats = std::map<QString, ControlPostChat>{
		{ u"1/2"_q, { ControlPostList::Ask, true } },
		{ u"1/3"_q, { ControlPostList::Unlocked, false } },
		{ u"9/3"_q, { ControlPostList::Locked, true } },
	};
	Check(ParseControlPostChats(SerializeControlPostChats(chats)) == chats, "chat lists survive storage");
	for (const auto bad : { "", "x", "{}", "[1]", "[{\"key\":\"1/2\"}]", "[{\"key\":\"1/2\",\"list\":\"all\"}]",
			"[{\"list\":\"locked\",\"change\":true}]" }) {
		Check(ParseControlPostChats(bad).empty(), "damaged or unknown entries give no access");
	}
	Check(!ParseControlPostChats("[{\"key\":\"1/2\",\"list\":\"ask\",\"change\":\"yes\"}]").at(u"1/2"_q).change,
		"a damaged access flag stays read-only");
}

void CheckApprovals() {
	const auto now = qint64(1'800'000'000);
	const auto hour = qint64(3600);
	const auto key = u"1/2"_q;
	const auto read = std::vector<ControlApproval>{ { key, false, false, now + 24 * hour } };
	const auto change = std::vector<ControlApproval>{ { key, true, true, now + 24 * hour } };
	Check(ParseControlApprovals(SerializeControlApprovals(change)) == change, "approvals survive storage");
	Check(ControlApprovedUntil(read, key, false, false, now, 24) == now + 24 * hour, "approved for the whole length");
	Check(!ControlApprovedUntil(read, key, true, false, now, 24), "reading does not approve changing");
	Check(ControlApprovedUntil(change, key, false, false, now, 24) != 0, "changing approves reading");
	Check(!ControlApprovedUntil(change, u"1/3"_q, false, false, now, 24), "another chat is not approved");
	Check(ControlApprovedUntil(read, key, false, false, now + 24 * hour - 1, 24) != 0
		&& !ControlApprovedUntil(read, key, false, false, now + 24 * hour, 24), "expires on time");
	Check(!ControlApprovedUntil(read, key, false, false, now - 1, 24), "a clock set back does not extend it");
	Check(!ControlApprovedUntil(read, key, false, true, now, 24), "an approval stops at the lock by default");
	Check(ControlApprovedUntil(change, key, true, true, now, 24) == now + 24 * hour
		&& ControlApprovedUntil(change, key, false, true, now, 24) != 0
		&& !ControlApprovedUntil(change, key, true, true, now + 24 * hour, 24), "locked access ends with its approval");
	const auto older = ParseControlApprovals("[{\"key\":\"1/2\",\"change\":true,\"until\":1800003600}]");
	Check(older.size() == 1 && !older.front().locked, "a stored approval without the flag stays unlocked only");
	const auto capped = CapControlApprovals(read, now, 1);
	Check(ControlApprovedUntil(capped, key, false, false, now, 1) == now + hour
		&& !ControlApprovedUntil(capped, key, false, false, now + 23 * hour + 1, 1), "a shorter length never revives later");
	Check(CapControlApprovals(read, now, 72) == read, "a longer length leaves given approvals alone");
}

void CheckArguments() {
	const auto list = Parse("posts.list", R"({"chat":"@todo","limit":100,"before":7,"search":"milk","account":1,"timeout_ms":5000})");
	Check(list && list->limit == 100 && list->before == 7 && list->search == u"milk"_q && list->account == 1, "list arguments");
	Check(Parse("posts.chats", "{}") && !Parse("posts.chats", R"({"chat":"me"})"), "chats takes no chat");
	const auto edit = Parse("posts.edit", R"({"chat":"me","ids":[5],"text":"<b>x</b>","parse_mode":"html"})");
	Check(edit && edit->ids == std::vector<int>{ 5 } && edit->mode == ControlParseMode::Html, "edit arguments");
	const auto remove = Parse("posts.delete", R"({"chat":"me","ids":[5,2147483647],"with_media":true})");
	Check(remove && remove->ids.size() == 2 && remove->withMedia, "delete arguments");
	Check(!Parse("posts.delete", R"({"chat":"me","ids":[5]})")->withMedia, "media needs an explicit flag");
	for (const auto &[command, arguments] : std::vector<std::pair<const char*, const char*>>{
			{ "posts.list", "{}" },
			{ "posts.list", R"({"chat":"Some chat"})" },
			{ "posts.list", R"({"chat":"me","limit":0})" },
			{ "posts.list", R"({"chat":"me","limit":101})" },
			{ "posts.list", R"({"chat":"me","before":-1})" },
			{ "posts.list", R"({"chat":"me","before":1.5})" },
			{ "posts.list", R"({"chat":"me","ids":[1]})" },
			{ "posts.list", R"({"chat":"me","timeout_ms":10})" },
			{ "posts.get", R"({"chat":"me"})" },
			{ "posts.get", R"({"chat":"me","ids":[]})" },
			{ "posts.get", R"({"chat":"me","ids":[0]})" },
			{ "posts.get", R"({"chat":"me","ids":[1.5]})" },
			{ "posts.get", R"({"chat":"me","ids":["1"]})" },
			{ "posts.get", R"({"chat":"me","ids":[4,4]})" },
			{ "posts.get", R"({"chat":"me","ids":[2147483648]})" },
			{ "posts.edit", R"({"chat":"me","ids":[1]})" },
			{ "posts.edit", R"({"chat":"me","ids":[1,2],"text":"x"})" },
			{ "posts.edit", R"({"chat":"me","ids":[1],"text":" "})" },
			{ "posts.edit", R"({"chat":"me","ids":[1],"text":"x","parse_mode":"rich"})" },
			{ "posts.delete", R"({"chat":"me","ids":[1],"with_media":"yes"})" },
			{ "posts.delete", R"({"chat":"me","ids":[1],"force":true})" },
		}) {
		Check(!Parse(command, arguments), arguments);
	}
}

void CheckFit() {
	const auto post = [](int id, int size) {
		return QJsonObject{ { u"id"_q, id }, { u"text"_q, QString(size, u'x') } };
	};
	auto none = QJsonArray();
	Check(FitControlPosts(none, 1000) == 0, "no posts");
	auto posts = QJsonArray{ post(3, 300), post(2, 300), post(1, 600) };
	Check(FitControlPosts(posts, 1000) == 2 && posts.size() == 3, "stop before the reply overflows");
	auto large = post(1, 300);
	large.insert(u"html"_q, QString(2000, u'y'));
	auto formatted = QJsonArray{ large };
	Check(FitControlPosts(formatted, 1000) == 1
		&& !formatted[0].toObject().contains(u"html"_q)
		&& formatted[0].toObject().value(u"text"_q).toString().size() == 300
		&& formatted[0].toObject().value(u"shortened"_q).toBool(), "formatting goes before text");
	auto huge = QJsonArray{ post(1, 60000) };
	huge[0] = [&] {
		auto value = huge[0].toObject();
		value.insert(u"text"_q, u"é\"\n"_q.repeated(40000));
		value.insert(u"transcript"_q, u"слово "_q.repeated(20000));
		return value;
	}();
	Check(FitControlPosts(huge, kControlPostsBytes) == 1
		&& QJsonDocument(huge).toJson(QJsonDocument::Compact).size() <= kControlPostsBytes + 2
		&& huge[0].toObject().value(u"shortened"_q).toBool()
		&& !EncodeControlReply(1, { QJsonObject{ { u"posts"_q, huge } } }).contains("exceeds"),
		"one oversized post always fits the reply and says it was shortened");
}

} // namespace

int main() {
	CheckPolicy();
	CheckStorage();
	CheckApprovals();
	CheckArguments();
	CheckFit();
	std::printf("control posts: %d checks, %d failures\n", Checks, Failures);
	return Failures ? 1 : 0;
}
