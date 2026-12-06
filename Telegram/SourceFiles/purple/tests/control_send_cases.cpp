#include "purple/purple_control_send.h"

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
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

void CheckDestinations() {
	for (const auto self : {u"me", u"saved"}) {
		const auto parsed = ParseControlDestination(self);
		Check(parsed && parsed->kind == ControlDestinationKind::Saved, "Saved Messages token");
	}
	const auto username = ParseControlDestination(u"@a_b123");
	Check(username && username->username == u"a_b123"_q, "username without @");
	const auto user = ParseControlDestination(u"123");
	const auto group = ParseControlDestination(u"-123");
	const auto channel = ParseControlDestination(u"-1000000000123");
	Check(user && user->peerId == 123, "numeric user");
	Check(group && group->peerId == (1ULL << 48) + 123, "marked basic group");
	Check(channel && channel->peerId == (2ULL << 48) + 123, "marked channel");
	const auto internal = ParseControlDestination(u"562949953421435");
	Check(internal && channel && internal->peerId == channel->peerId, "internal channel peer ID");
	for (const auto value : {u"@", u"Some chat", u"@name\n", u"04", u"0", u" 123", u"+123",
			u"-1000000000000", u"-9223372036854775808", u"844424930131969"}) {
		Check(!ParseControlDestination(value), "invalid or ambiguous destination");
	}
}

void CheckPolicy() {
	auto policy = ControlPolicy();
	const auto command = u"message.send"_q;
	Check(AuthorizeControlCommand(command, policy).code == u"automation-disabled"_q, "master defaults off");
	policy.enabled = true;
	Check(AuthorizeControlCommand(command, policy).code == u"capability-off"_q, "send defaults off");
	Check(!ControlCommandNames().contains(command) && ControlCommandNames(true).contains(command),
		"hello advertises send only when enabled");
	policy.groups[kControlSendGroup] = true;
	auto dispatched = 0;
	auto result = ControlResult();
	DispatchControlRequest({ 1, command }, policy, {}, {},
		[&](ControlResult reply) { result = std::move(reply); });
	Check(result.code == u"unsupported"_q, "missing send adapter refuses without falling through to a window operation");
	DispatchControlRequest({ 1, command }, policy, {}, {},
		[&](ControlResult reply) { result = std::move(reply); }, {}, {},
		[&](const ControlRequest &, const ControlPolicy &, ControlReply reply) {
			++dispatched;
			reply({});
		});
	Check(dispatched == 1 && result.code.isEmpty(), "message.send uses the dedicated app adapter");
	for (const auto locked : { false, true }) {
		for (const auto saved : { false, true }) {
			for (const auto exception : { false, true }) {
				for (const auto hidden : { false, true }) {
					for (const auto savedWhileLocked : { false, true }) {
						for (const auto otherWhileLocked : { false, true }) {
							policy.locked = locked;
							policy.allowLocked[int(ControlLockUnit::SendSaved)] = savedWhileLocked;
							policy.allowLocked[int(ControlLockUnit::SendOther)] = otherWhileLocked;
							policy.sendExceptions = exception
								? QSet<QString>{ u"481/189"_q } : QSet<QString>{ u"623/189"_q };
							const auto target = ControlSendTarget{ saved, hidden, u"481/189"_q };
							const auto allowed = !locked || (saved ? savedWhileLocked : otherWhileLocked || exception);
							const auto expected = !allowed ? u"locked"_q : hidden && !saved ? u"hidden"_q : QString();
							Check(AuthorizeControlCommand(command, policy, ControlMediaKind::Unspecified, true,
								target).code == expected, "account-scoped send policy and Work Mode precedence");
						}
					}
				}
			}
		}
	}
}

void CheckPayloadAndFiles() {
	const auto line = QByteArray(R"({"v":1,"id":2,"cmd":"message.send","args":{"destination":"me","text":"# Heading","parse_mode":"rich","files":["/a"],"max_parts":0,"timeout_ms":90000,"album":false,"silent":true,"account":2}})");
	const auto parsed = ParseControlRequest(line);
	const auto args = parsed.request ? ParseControlSend(*parsed.request) : std::nullopt;
	Check(args && args->mode == ControlParseMode::Rich && args->maxParts == 0
		&& args->paths.size() == 1 && !args->album && args->silent && args->account == 2,
		"rich JSON supports uploads, explicit account, timeout and uncapped text");
	Check(parsed.request && ControlSendTimeout(*parsed.request) == 90000, "send timeout wire value");
	const auto many = line + QByteArray(100000, ' ');
	Check(ParseControlRequest(many).request.has_value(), "large send frame fits its request bound");
	Check(!ParseControlRequest(QByteArray(R"({"v":1,"id":2,"cmd":"ping","args":{}})")
		+ QByteArray(100000, ' ')).request, "other commands keep the ordinary frame bound");
	auto dir = QTemporaryDir();
	const auto file = dir.filePath(u"media.txt"_q);
	auto output = QFile(file);
	Check(dir.isValid() && output.open(QIODevice::WriteOnly), "prepare temporary test attachment");
	Check(output.write("1234") == 4, "write test attachment");
	output.close();
	Check(CheckControlSendFile(file, 4).code.isEmpty(), "regular readable file at the limit");
	Check(CheckControlSendFile(file, 3).code == u"invalid-file"_q, "over-limit file");
	Check(CheckControlSendFile(dir.path(), 4).code == u"invalid-file"_q, "directory refused");
	Check(CheckControlSendFile(dir.filePath(u"missing"_q), 4).code == u"invalid-file"_q, "missing file refused");
	Check(CheckControlSendFile(u"relative.txt"_q, 4).code == u"invalid-file"_q, "relative file refused");
}

void CheckSplit() {
	for (const auto mode : { ControlParseMode::Plain, ControlParseMode::Markdown, ControlParseMode::Html }) {
		const auto text = QString(4097, u'x');
		Check(SplitControlSendText(text, mode).size() == 2, "ordinary modes use a 4096 character limit");
		Check(SplitControlSendText(text, mode, {}, 1).empty(), "same fallback cap in every ordinary mode");
	}
	const auto richText = QString(32769, u'x');
	Check(SplitControlSendText(richText, ControlParseMode::Rich).size() == 2, "rich character limit");
	Check(SplitControlSendText(richText, ControlParseMode::Rich, {}, 1).empty(), "same fallback cap in rich mode");
	const auto emoji = u"😀"_q.repeated(4097);
	const auto emojiParts = SplitControlSendText(emoji, ControlParseMode::Plain);
	Check(emojiParts.size() == 2 && emojiParts.front().length == 8192,
		"hard boundaries preserve surrogate pairs and count complete characters");
	const auto original = u"First paragraph.\n\nSecond paragraph.\n\nLast paragraph."_q;
	const auto split = SplitControlSendText(original, ControlParseMode::Rich, {}, 0, 40);
	Check(split.size() == 2 && split.front().text(original) == u"First paragraph.\n\nSecond paragraph.\n\n"_q,
		"prefer a blank line between top-level blocks");
	for (const auto &block : {
			u"```cpp\ncall(1);\ncall(2);\n```\n"_q,
			u"| a | b |\n|---|---|\n| 1 | 2 |\n"_q,
			u"<details>\na\n\nb\n</details>\n"_q,
			u"$$\nx + y\\\\\n\nz\n$$\n"_q,
			u"- first line\n  continuation\n"_q,
		}) {
		const auto text = QString(24, u'x') + u"\n\n"_q + block + u"\nAfter."_q;
		const auto parts = SplitControlSendText(text, ControlParseMode::Rich, {}, 0, 42);
		Check(parts.size() == 2 && parts.back().text(text).contains(block),
			"prefer a coarser cut around a fence, table, details, math or list item");
	}
	const auto fence = u"```cpp\nfirst line\nsecond line\nthird line\nfourth line\n```"_q;
	const auto fenced = SplitControlSendText(fence, ControlParseMode::Rich, {}, 0, 34);
	Check(fenced.size() > 1, "overlong fence splits");
	for (const auto &part : fenced) {
		const auto text = part.text(fence);
		Check(text.startsWith(u"```cpp\n"_q) && text.endsWith(u"```"_q) && text.size() <= 34,
			"overlong fence closes and reopens every piece");
	}
	const auto pre = u"Before.\n\none\ntwo\nthree\nfour\n\nAfter."_q;
	const auto preParts = SplitControlSendText(pre, ControlParseMode::Html, { { 9, 28, true } }, 0, 20);
	Check(!preParts.empty() && preParts.front().text(pre) == u"Before.\n\n"_q,
		"prefer a cut outside a rendered code block before splitting it internally");
	const auto entity = u"123456 linked text rest"_q;
	for (const auto mode : { ControlParseMode::Markdown, ControlParseMode::Html }) {
		const auto protectedParts = SplitControlSendText(entity, mode, { { 7, 18 } }, 0, 13);
		Check(protectedParts.size() > 1 && protectedParts.front().length == 7
			&& protectedParts[1].text(entity).startsWith(u"linked text"_q),
			"a formatted link or inline entity survives a split intact");
	}
	const auto table = u"| A | B |\n|---|---|\n"_q + u"| x | y |\n"_q.repeated(502);
	Check(SplitControlSendText(table, ControlParseMode::Rich).size() > 1, "table rows count toward rich block limit");
	const auto retryText = u"One paragraph.\n\nTwo paragraphs.\n\nThree paragraphs."_q;
	const auto retry = SplitRejectedControlRichPart(retryText);
	Check(ControlRichBlockError(u"MESSAGE_TOO_LONG") && !ControlRichBlockError(u"CHAT_WRITE_FORBIDDEN")
		&& retry.size() == 2 && retry[0] + retry[1] == retryText,
		"only length/block rejection triggers a two-piece retry without losing text");
	Check(TrimControlRichText(u" \n \n    code\n "_q) == u"    code"_q,
		"leading blank lines and trailing spaces trim without destroying indented code");
}

} // namespace

int main() {
	CheckDestinations();
	CheckPolicy();
	CheckPayloadAndFiles();
	CheckSplit();
	std::printf("control send: %d checks, %d failures\n", Checks, Failures);
	return Failures ? 1 : 0;
}
