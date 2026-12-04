#pragma once

namespace Purple::KillBackward {

// M-DEL in a text field, as Doom's kill-whitespace-or-word-backward: after
// blanks it deletes only the blanks, at the start of a line only the line
// break, otherwise the run of word characters (letters, digits, marks) or of
// punctuation the text ends in. It never crosses the start of the line. The
// evilify skill's templates/kill-backward.js states the same rule.
enum class Kind {
	Newline,
	Blank,
	Word,
	Punct,
};

// Where M-DEL's deletion starts for a cursor at pos; kindAt(i) classifies
// the character at index i of the text.
template <typename KindAt>
int Start(int pos, KindAt &&kindAt) {
	if (pos <= 0) {
		return 0;
	}
	const auto kind = kindAt(pos - 1);
	if (kind == Kind::Newline) {
		return pos - 1;
	}
	auto i = pos - 1;
	while (i > 0 && kindAt(i - 1) == kind) {
		--i;
	}
	return i;
}

} // namespace Purple::KillBackward
