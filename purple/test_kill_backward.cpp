#include "purple/purple_kill_backward.h"

#include <cctype>
#include <iostream>
#include <string>

namespace {

using Purple::KillBackward::Kind;

Kind AsciiKind(char ch) {
	if (ch == '\n') return Kind::Newline;
	if (ch == ' ' || ch == '\t') return Kind::Blank;
	return std::isalnum(static_cast<unsigned char>(ch)) ? Kind::Word : Kind::Punct;
}

// The text left after M-DEL with the cursor at the end.
std::string Kill(const std::string &text) {
	const auto start = Purple::KillBackward::Start(int(text.size()), [&](int i) {
		return AsciiKind(text[i]);
	});
	return text.substr(0, start);
}

} // namespace

int main() {
	auto checks = 0;
	auto failures = 0;
	const auto expect = [&](const std::string &text, const std::string &left) {
		++checks;
		const auto got = Kill(text);
		if (got != left) {
			++failures;
			std::cerr << "FAIL: \"" << text << "\" left \"" << got << "\", want \"" << left << "\"\n";
		}
	};
	expect("foo bar   ", "foo bar");
	expect("foo\n", "foo");
	expect("foo.bar", "foo.");
	expect("foo..", "foo");
	expect("foo bar", "foo ");
	expect("x\t \t", "x");
	expect("a\nbar", "a\n");
	expect("a\n..", "a\n");
	expect("", "");
	std::cout << checks - failures << "/" << checks << " kill-backward checks passed\n";
	return failures ? 1 : 0;
}
