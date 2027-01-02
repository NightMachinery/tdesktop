/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_proxy_file_rules.h"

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

using namespace Purple;
using Type = ProxyFileEntry::Type;
using Mode = ProxyFileCurrent::Mode;
using Action = ProxyFilePlan::Action;

const auto kFirst = QByteArray(
	"[[proxies]]\ntype = \"socks5\"\nhost = \"127.0.0.1\"\nport = 10810\n");
const auto kSecond = QByteArray(
	"[[proxies]]\ntype = \"socks5\"\nhost = \"127.0.0.1\"\nport = 1819\n");

[[nodiscard]] ProxyFileEntry Local(int port) {
	return { .type = Type::Socks5, .host = "127.0.0.1", .port = port };
}

[[nodiscard]] ProxyFile Read(const QByteArray &bytes) {
	const auto parsed = ParseProxyFile(bytes);
	EXPECT(parsed.file, "parses");
	EXPECT(parsed.warnings.empty(), "no warnings");
	return parsed.file.value_or(ProxyFile());
}

[[nodiscard]] size_t Rejected(const QByteArray &bytes) {
	const auto parsed = ParseProxyFile(bytes);
	EXPECT(parsed.file, "one bad proxy leaves the file usable");
	EXPECT(!parsed.warnings.empty(), "a bad proxy warns");
	for (const auto &warning : parsed.warnings) {
		EXPECT(!warning.contains("hunter2"), "a warning shows no password");
		EXPECT(!warning.contains("example"), "a warning shows no host");
	}
	return parsed.file ? parsed.file->proxies.size() : 99;
}

void TestRead() {
	const auto two = Read("auto_switch_p = true\nauto_switch_after_s = 5\n"
		+ kFirst + kSecond);
	EXPECT(two.enabled, "on unless the file says otherwise");
	EXPECT(two.autoSwitch == true, "automatic switching is read");
	EXPECT(two.autoSwitchAfter == 5, "its delay is read");
	EXPECT(two.proxies == (std::vector{ Local(10810), Local(1819) }),
		"both proxies, in the file's order");

	const auto plain = Read(kFirst);
	EXPECT(!plain.autoSwitch && !plain.autoSwitchAfter, "unset stays unset");
	EXPECT(Read(kFirst + kFirst).proxies.size() == 1, "a repeat counts once");
	EXPECT(Read("").proxies.empty(), "an empty file is legal");
	EXPECT(!Read("enabled_p = false\n" + kFirst).enabled, "enabled_p");

	const auto full = Read("[[proxies]]\ntype = \"http\"\nhost = \"example.com\"\n"
		"port = 8080\nuser = \"me\"\npassword = \"hunter2\"\n"
		"[[proxies]]\ntype = \"mtproto\"\nhost = \"example.org\"\nport = 443\n"
		"secret = \"00112233445566778899aabbccddeeff\"\n");
	EXPECT(full.proxies.size() == 2, "http and mtproto");
	EXPECT(full.proxies[0].type == Type::Http
		&& full.proxies[0].user == "me"
		&& full.proxies[0].password == "hunter2", "a login");
	EXPECT(full.proxies[1].type == Type::Mtproto
		&& full.proxies[1].password == "00112233445566778899aabbccddeeff",
		"a secret");
}

void TestRejected() {
	const auto head = QByteArray("[[proxies]]\nhost = \"example.com\"\n");
	EXPECT(Rejected(head + "port = 1\n") == 0, "no type");
	EXPECT(Rejected(head + "port = 1\ntype = \"socks4\"\n") == 0, "bad type");
	EXPECT(Rejected(head + "type = \"socks5\"\n") == 0, "no port");
	EXPECT(Rejected(head + "type = \"socks5\"\nport = 0\n") == 0, "port 0");
	EXPECT(Rejected(head + "type = \"socks5\"\nport = 65536\n") == 0, "port");
	EXPECT(Rejected(head + "type = \"socks5\"\nport = \"1\"\n") == 0, "text");
	EXPECT(Rejected("[[proxies]]\ntype = \"http\"\nport = 1\n") == 0, "no host");
	EXPECT(Rejected(head + "type = \"mtproto\"\nport = 1\n") == 0, "no secret");
	EXPECT(Rejected(head + "type = \"mtproto\"\nport = 1\nsecret = \"ab\"\n"
		"password = \"hunter2\"\n") == 0, "secret and password");
	EXPECT(Rejected(head + "type = \"socks5\"\nport = 1\n"
		"secret = \"hunter2\"\n") == 0, "a secret on socks5");
	EXPECT(Rejected(head + "type = \"socks5\"\nport = 1\n"
		"pasword = \"hunter2\"\n") == 1, "a misspelt key warns");
	EXPECT(Rejected(head + "port = 1\n" + kSecond) == 1, "the good one stays");
	EXPECT(Rejected("proxies = 1\n") == 0, "proxies as a number");
	EXPECT(Rejected("proxies = [ 1 ]\n") == 0, "a proxy as a number");
	EXPECT(Rejected("auto_switch_after_s = 7\n" + kFirst) == 1, "bad delay");
	EXPECT(Rejected("enabled_p = 1\n" + kFirst) == 1, "a number for a flag");

	const auto broken = ParseProxyFile("[[proxies]\n");
	EXPECT(!broken.file, "broken TOML is not applied");
	EXPECT(broken.warnings.size() == 1, "and says where");
}

void TestLowData() {
	const auto tunnel = [](const char *use, int port = 1080) {
		return kSecond.chopped(5) + QByteArray::number(port)
			+ "\nuser = \"me\"\npassword = \"hunter2\"\nlow_data = " + use
			+ "\n";
	};
	auto entry = Local(1080);
	entry.user = "me";
	entry.password = "hunter2";

	const auto both = Read(tunnel("\"fallback\"") + kFirst);
	EXPECT(both.proxies == std::vector{ Local(10810) },
		"a low_data proxy is not one of the usual ones");
	EXPECT(both.lowData == entry && !both.lowDataAlways, "fallback");
	EXPECT(Read(tunnel("\"always\"")).lowDataAlways, "always");
	EXPECT(!Read(kFirst).lowData, "none unless marked");
	EXPECT(PlanProxyFile(Read(tunnel("\"always\"")), std::nullopt, {}).action
			== Action::Keep,
		"alone in the file it does not change the usual connection");

	for (const auto use : { "\"sometimes\"", "true", "1" }) {
		EXPECT(Rejected(tunnel(use)) == 0, "never a usual proxy by mistake");
		EXPECT(!ParseProxyFile(tunnel(use)).file->lowData, "nor a tunnel");
	}
	EXPECT(Rejected("[[proxies]]\ntype = \"http\"\nhost = \"example.com\"\n"
		"port = 1\nlow_data = \"always\"\n") == 0, "socks5 only");
	const auto two = ParseProxyFile(
		tunnel("\"fallback\"") + tunnel("\"always\"", 1081));
	EXPECT(two.warnings.size() == 1 && two.file->lowData == entry,
		"the first of two");
}

void TestPlan() {
	const auto use = ProxyFilePlan{ Action::Use, 0, true };
	const auto stay = ProxyFilePlan{ Action::Keep, -1, true };
	const auto hands = ProxyFilePlan{};
	const auto both = Read(kFirst + kSecond);
	const auto second = Read(kSecond);
	const auto off = Read("enabled_p = false\n" + kFirst);
	const auto on = [](int port) {
		return ProxyFileCurrent{ Mode::Enabled, Local(port), false };
	};
	const auto fresh = ProxyFileCurrent();

	EXPECT(PlanProxyFile(both, {}, fresh) == use, "a new install uses it");
	EXPECT(PlanProxyFile(off, {}, fresh) == stay, "enabled_p = false only adds");
	EXPECT(PlanProxyFile(Read(""), {}, fresh) == stay, "nothing to use");

	EXPECT(PlanProxyFile(both, {}, on(5)) == hands, "a proxy set by hand");
	EXPECT(PlanProxyFile(both, {}, { Mode::Disabled }) == hands, "turned off");
	EXPECT(PlanProxyFile(both, {}, { Mode::System, {}, false }) == hands,
		"a list without a proxy in use");

	EXPECT(PlanProxyFile(both, second, on(1819)) == stay,
		"the proxy in use is still in the file");
	EXPECT(PlanProxyFile(second, both, on(10810)) == use,
		"the proxy in use left the file");
	EXPECT(PlanProxyFile(second, both, on(5)) == hands,
		"another one chosen since");
	EXPECT(PlanProxyFile(both, second, { Mode::Disabled, Local(1819), false })
		== hands, "turned off since");
	EXPECT(PlanProxyFile(both, second, { Mode::System, Local(1819), false })
		== hands, "switched to the system proxy since");
	EXPECT(PlanProxyFile(both, off, { Mode::System, {}, false }) == use,
		"the file turns it on later");
	EXPECT(PlanProxyFile(off, both, on(1819))
		== (ProxyFilePlan{ Action::TurnOff, -1, true }),
		"and off again");
	EXPECT(PlanProxyFile(both, second, {
		Mode::Enabled,
		ProxyFileEntry{ Type::Other, "127.0.0.1", 1819 },
		false,
	}) == hands, "a proxy of a kind the file cannot name");
}

} // namespace

int main() {
	TestRead();
	TestRejected();
	TestLowData();
	TestPlan();
	std::printf("%d checks, %d failures\n", gChecks, gFailures);
	return gFailures ? 1 : 0;
}
