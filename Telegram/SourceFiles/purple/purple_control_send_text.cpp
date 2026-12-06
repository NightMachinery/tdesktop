#include "purple/purple_control_send_text.h"

#include <QtCore/QRegularExpression>
#include <algorithm>
#include <utility>

namespace Purple {
namespace {

struct Line {
	qsizetype end = 0;
	int characters = 0;
	int blocks = 0;
	bool blank = false;
	bool inside = false;
	QString fence;
	QString fenceBefore;
};

const auto kListItem = QRegularExpression(
	QStringLiteral(R"(^\s*(?:[-*+]|\d+[.)])\s+)"));
const auto kLeadingBlank = QRegularExpression(QStringLiteral(R"(\A(?:[ \t]*\r?\n)+)"));

QString FenceMarker(QStringView line) {
	if (line.isEmpty() || (line.front() != u'`' && line.front() != u'~')) {
		return {};
	}
	auto length = qsizetype(1);
	while (length < line.size() && line[length] == line.front()) {
		++length;
	}
	return (length >= 3) ? line.first(length).toString() : QString();
}

int CharacterCount(QStringView text);

std::vector<Line> FindLines(QStringView text, bool markdown) {
	auto result = std::vector<Line>();
	auto fence = QString();
	auto opening = QString();
	auto details = 0;
	auto math = false;
	auto paragraph = false;
	auto table = false;
	auto blocks = 0;
	auto characters = 0;
	for (auto start = qsizetype(0); start < text.size();) {
		const auto newline = text.indexOf(u'\n', start);
		const auto end = newline < 0 ? text.size() : newline + 1;
		const auto line = text.sliced(start, end - start).trimmed();
		const auto blank = line.isEmpty();
		const auto fenceBefore = opening;
		characters += CharacterCount(text.sliced(start, end - start));
		const auto marker = markdown ? FenceMarker(line) : QString();
		const auto wasInside = !fence.isEmpty() || math || details > 0;
		const auto tableRow = markdown && line.count(u'|') >= 2 && !wasInside;
		if (!fence.isEmpty()) {
			if (marker.startsWith(fence) && line.sliced(marker.size()).isEmpty()) {
				fence.clear();
				opening.clear();
			}
		} else if (!marker.isEmpty()) {
			fence = marker;
			opening = line.toString();
			++blocks;
		} else if (markdown && line.startsWith(u"$$")) {
			if (!math) {
				++blocks;
			}
			if (line.size() == 2 || !line.endsWith(u"$$")) {
				math = !math;
			}
		} else if (!math && !blank) {
			const auto lower = markdown ? line.toString().toLower() : QString();
			const auto opens = lower.count(QStringLiteral("<details"));
			const auto closes = lower.count(QStringLiteral("</details>"));
			details = std::max(0, details + int(opens - closes));
			if (!paragraph || tableRow || opens || closes
				|| (markdown && (line.startsWith(u'#') || line.startsWith(u'>')
					|| kListItem.matchView(line).hasMatch()))) {
				++blocks;
			}
		}
		const auto rest = text.sliced(end);
		const auto nextBreak = rest.indexOf(u'\n');
		const auto next = rest.first(nextBreak < 0 ? rest.size() : nextBreak);
		const auto tableContinues = tableRow && next.count(u'|') >= 2;
		const auto listContinuation = markdown && !blank && !table && !next.isEmpty()
			&& (next.front() == u' ' || next.front() == u'\t')
			&& !next.trimmed().isEmpty();
		result.push_back({
			.end = end,
			.characters = characters,
			.blocks = blocks,
			.blank = blank,
			.inside = !fence.isEmpty() || math || details > 0 || tableContinues || listContinuation,
			.fence = opening,
			.fenceBefore = fenceBefore,
		});
		paragraph = !blank;
		table = tableRow;
		start = end;
	}
	return result;
}

qsizetype AdvanceCharacters(QStringView text, qsizetype start, int count) {
	auto pos = start;
	while (pos < text.size() && count-- > 0) {
		const auto pair = text[pos].isHighSurrogate() && pos + 1 < text.size()
			&& text[pos + 1].isLowSurrogate();
		pos += pair ? 2 : 1;
	}
	return pos;
}

int CharacterCount(QStringView text) {
	auto result = 0;
	for (const auto ch : text) {
		result += !ch.isLowSurrogate();
	}
	return result;
}

QString ClosingFence(const QString &opening) {
	return opening.isEmpty() ? QString() : QStringLiteral("\n") + FenceMarker(opening);
}

class Boundaries final {
public:
	Boundaries(std::vector<ControlTextSpan> entities, bool blocks) {
		std::sort(entities.begin(), entities.end(), [](const auto &a, const auto &b) {
			return a.from < b.from;
		});
		for (const auto &[from, to, block] : entities) {
			if (block != blocks) {
				continue;
			}
			if (!_spans.empty() && _spans.back().second > from) {
				_spans.back().second = std::max(_spans.back().second, to);
			} else {
				_spans.emplace_back(from, to);
			}
		}
	}

	[[nodiscard]] qsizetype before(qsizetype position) const {
		const auto i = std::lower_bound(_spans.begin(), _spans.end(), position,
			[](const auto &span, qsizetype target) { return span.first < target; });
		if (i != _spans.begin() && std::prev(i)->second > position) {
			return std::prev(i)->first;
		}
		return position;
	}

private:
	std::vector<std::pair<qsizetype, qsizetype>> _spans;
};

} // namespace

QString ControlTextPart::text(QStringView source) const {
	return prefix + source.sliced(offset, length) + suffix;
}

QString TrimControlRichText(QString text) {
	text.remove(kLeadingBlank);
	while (!text.isEmpty() && text.back().isSpace()) {
		text.chop(1);
	}
	return text;
}

std::vector<ControlTextPart> SplitControlSendText(
		QStringView text,
		ControlParseMode mode,
		const std::vector<ControlTextSpan> &entities,
		int maxParts,
		int characterLimit) {
	const auto rich = mode == ControlParseMode::Rich;
	const auto markdown = rich || mode == ControlParseMode::Markdown;
	const auto limit = characterLimit > 0 ? characterLimit : rich ? 32768 : 4096;
	const auto lines = FindLines(text, markdown);
	const auto boundaries = Boundaries(entities, false);
	const auto blockBoundaries = Boundaries(entities, true);
	auto result = std::vector<ControlTextPart>();
	auto opening = QString();
	for (auto start = qsizetype(0); start < text.size();) {
		const auto prefix = opening.isEmpty() ? QString() : opening + u'\n';
		const auto budget = limit - CharacterCount(prefix);
		const auto hardEnd = boundaries.before(AdvanceCharacters(text, start, budget));
		if (hardEnd <= start) {
			return {};
		}
		const auto first = std::upper_bound(lines.begin(), lines.end(), start,
			[](qsizetype offset, const Line &line) { return offset < line.end; });
		const auto blocksBefore = (first == lines.begin()) ? 0 : std::prev(first)->blocks;
		const auto charactersBefore = first->characters
			- CharacterCount(text.sliced(start, first->end - start));
		auto blank = lines.end();
		auto block = lines.end();
		auto inner = lines.end();
		auto current = first;
		for (; current != lines.end() && current->end <= hardEnd; ++current) {
			if (rich && current->blocks - blocksBefore > 500) {
				break;
			}
			if (boundaries.before(current->end) != current->end) {
				continue;
			}
			if (!current->inside && blockBoundaries.before(current->end) == current->end) {
				block = current;
				if (current->blank) {
					blank = current;
				}
			} else if ((current->fence.isEmpty() || !current->fenceBefore.isEmpty())
				&& CharacterCount(ClosingFence(current->fence))
					<= budget - (current->characters - charactersBefore)) {
				inner = current;
			}
		}
		auto end = hardEnd;
		auto nextOpening = QString();
		if (hardEnd != text.size() || current != lines.end()) {
			const auto cut = (blank != lines.end()) ? blank
				: (block != lines.end()) ? block : inner;
			if (cut != lines.end()) {
				end = cut->end;
				nextOpening = cut->fence;
			} else {
				if (current != lines.end()) {
					nextOpening = current->fenceBefore;
				}
				end = boundaries.before(AdvanceCharacters(
					text, start, budget - CharacterCount(ClosingFence(nextOpening))));
				const auto space = text.lastIndexOf(u' ', end - 1);
				if (space > start && boundaries.before(space + 1) == space + 1) {
					end = space + 1;
				}
			}
		}
		if (end <= start) {
			return {};
		}
		const auto suffix = ClosingFence(nextOpening);
		if (!prefix.isEmpty() || !suffix.isEmpty()
			|| !text.sliced(start, end - start).trimmed().isEmpty()) {
			result.push_back({ start, end - start, prefix, suffix });
			if (maxParts > 0 && result.size() > size_t(maxParts)) {
				return {};
			}
		}
		start = end;
		opening = std::move(nextOpening);
	}
	return result;
}

std::vector<QString> SplitRejectedControlRichPart(QStringView text) {
	const auto count = CharacterCount(text);
	const auto firstHalf = SplitControlSendText(text, ControlParseMode::Rich, {}, 0, (count + 1) / 2);
	auto result = std::vector<QString>();
	if (firstHalf.size() >= 2) {
		const auto &first = firstHalf[0];
		const auto &second = firstHalf[1];
		auto left = first.text(text);
		auto right = second.prefix + text.sliced(second.offset);
		if (CharacterCount(left) < count && CharacterCount(right) < count) {
			result.push_back(std::move(left));
			result.push_back(std::move(right));
		}
	}
	return result;
}

bool ControlRichBlockError(QStringView error) {
	return error == u"MESSAGE_TOO_LONG"
		|| error == u"RICH_MESSAGE_TOO_LONG"
		|| error == u"RICH_MESSAGE_TOO_MANY_BLOCKS"
		|| error == u"RICH_MESSAGE_BLOCKS_TOO_MUCH"
		|| error == u"RICH_MESSAGE_BLOCKS_TOO_MANY";
}

}
