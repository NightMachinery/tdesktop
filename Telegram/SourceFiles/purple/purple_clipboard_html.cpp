#include "purple/purple_clipboard_html.h"

#include "ui/text/text_html_tags.h"

#include <QtCore/QMimeData>

#include <algorithm>
#include <span>
#include <vector>

namespace Purple {
namespace {

constexpr auto kHtmlStart = QStringView(u"<html><body>");
constexpr auto kHtmlEnd = QStringView(u"</body></html>");
const auto kNbsp = u"&nbsp;"_q;
constexpr auto kTabWidth = 4;
constexpr auto kMaxDepth = 32;

struct Range {
	int from = 0;
	int end = 0;
};

enum class Kind { Text, Blank, Bullet, Ordered, Heading, Quote, Fence, Rule };

struct Marker {
	Kind kind = Kind::Text;
	int indent = 0;
	int content = 0;
	int number = 0;
	QChar character;
};

bool IsSpace(QChar ch) {
	return ch == u' ' || ch == u'\t';
}

int AdvanceColumn(int column, QChar ch) {
	return ch == u'\t' ? column + kTabWidth - column % kTabWidth : column + 1;
}

bool OnlySpaces(QStringView text) {
	return std::all_of(text.begin(), text.end(), IsSpace);
}

bool IsList(Kind kind) {
	return kind == Kind::Bullet || kind == Kind::Ordered;
}

QString PreserveSpacing(QStringView html) {
	auto result = QString();
	result.reserve(html.size());
	auto column = 0;
	auto lastSpace = qsizetype(-1);
	auto afterSpace = false;
	auto pre = false;
	const auto finishSpace = [&] {
		if (lastSpace >= 0) {
			result.replace(lastSpace, 1, kNbsp);
			lastSpace = -1;
		}
	};
	for (auto i = qsizetype(0); i < html.size();) {
		const auto ch = html[i];
		if (ch == u'<') {
			const auto end = html.indexOf(u'>', i) + 1;
			const auto tag = html.mid(i, end - i);
			if (tag.startsWith(u"<pre") || tag == u"</pre>") {
				pre = tag != u"</pre>";
				column = 0;
				afterSpace = false;
				finishSpace();
			} else if (tag == u"<br>"
				|| tag.startsWith(u"<blockquote")
				|| tag == u"</blockquote>") {
				column = 0;
				afterSpace = false;
				finishSpace();
			}
			result.append(tag);
			i = end;
		} else if (pre) {
			result.append(ch);
			++i;
		} else if (IsSpace(ch)) {
			const auto next = AdvanceColumn(column, ch);
			if (!column || afterSpace || ch == u'\t') {
				finishSpace();
				for (auto n = column; n < next; ++n) {
					result.append(kNbsp);
				}
			} else {
				lastSpace = result.size();
				result.append(ch);
			}
			column = next;
			afterSpace = true;
			++i;
		} else {
			const auto end = (ch == u'&') ? html.indexOf(u';', i) + 1 : i + 1;
			result.append(html.mid(i, end - i));
			i = end;
			++column;
			afterSpace = false;
			lastSpace = -1;
		}
	}
	finishSpace();
	return result;
}

QStringView HtmlBody(const QString &html) {
	return html.isEmpty()
		? QStringView()
		: QStringView(html).sliced(
			kHtmlStart.size(),
			html.size() - kHtmlStart.size() - kHtmlEnd.size());
}

const Range *Overlapping(const std::vector<Range> &ranges, Range area) {
	const auto i = std::partition_point(ranges.begin(), ranges.end(), [&](Range range) {
		return range.end <= area.from;
	});
	return (i != ranges.end() && i->from < area.end) ? &*i : nullptr;
}

void MergeRanges(std::vector<Range> &ranges) {
	std::ranges::sort(ranges, {}, &Range::from);
	auto count = size_t(0);
	for (const auto range : ranges) {
		if (count && ranges[count - 1].end >= range.from) {
			ranges[count - 1].end = std::max(ranges[count - 1].end, range.end);
		} else {
			ranges[count++] = range;
		}
	}
	ranges.resize(count);
}

class Formatter {
public:
	explicit Formatter(const TextForMimeData &text);
	QString render();

private:
	Marker marker(Range line) const;
	size_t opaqueEnd(std::span<const Range> lines, size_t first) const;
	size_t list(std::span<const Range> lines, Marker first, int depth);
	size_t quote(std::span<const Range> lines, int depth);
	size_t fence(std::span<const Range> lines, Marker first);
	void blocks(std::span<const Range> lines, int depth, bool tight = false);
	void literal(std::span<const Range> lines);
	void inlineText(Range range);

	const TextForMimeData &_text;
	std::vector<Range> _monospace;
	std::vector<Range> _opaque;
	std::vector<const EntityInText*> _entities;
	std::vector<const EntityInText*> _active;
	size_t _entity = 0;
	QString _html;

};

Formatter::Formatter(const TextForMimeData &text)
: _text(text) {
	for (const auto &entity : text.rich.entities) {
		if (!entity.validForText(int(text.rich.text.size()))) {
			continue;
		}
		_entities.push_back(&entity);
		const auto range = Range{ entity.offset(), entity.offset() + entity.length() };
		using enum EntityType;
		if (entity.type() == Pre || entity.type() == Code) {
			_monospace.push_back(range);
		}
		if (entity.type() == Pre || entity.type() == Blockquote) {
			_opaque.push_back(range);
		}
	}
	std::ranges::stable_sort(_entities, {}, &EntityInText::offset);
	MergeRanges(_monospace);
	MergeRanges(_opaque);
}

QString Formatter::render() {
	const auto text = QStringView(_text.rich.text);
	auto lines = std::vector<Range>();
	auto from = 0;
	for (auto i = 0; i < text.size(); ++i) {
		if (text[i] != u'\n' && text[i] != u'\r') {
			continue;
		}
		lines.push_back({ from, i });
		if (text[i] == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') {
			++i;
		}
		from = i + 1;
	}
	lines.push_back({ from, int(text.size()) });
	blocks(lines, 0);
	if (_html.isEmpty()) {
		const auto fallback = TextUtilities::TextForMimeDataToHtml(_text);
		_html = PreserveSpacing(HtmlBody(fallback));
	}
	return kHtmlStart.toString() + _html + kHtmlEnd;
}

Marker Formatter::marker(Range line) const {
	const auto text = QStringView(_text.rich.text);
	auto start = line.from;
	auto indent = 0;
	while (start < line.end && IsSpace(text[start])) {
		indent = AdvanceColumn(indent, text[start++]);
	}
	auto result = Marker{
		.kind = (start == line.end) ? Kind::Blank : Kind::Text,
		.indent = indent,
		.content = start,
	};
	if (start == line.end) {
		return result;
	}
	const auto ch = text[start];
	auto end = start + 1;
	while (end < line.end && text[end] == ch) {
		++end;
	}
	const auto length = end - start;
	const auto space = end < line.end && IsSpace(text[end]);
	const auto apply = [&](Kind kind, int content, int number = 0) {
		if (!Overlapping(_monospace, { start, content })) {
			result.kind = kind;
			result.content = content;
			result.number = number;
			result.character = ch;
		}
	};
	if (length >= 3 && (ch == u'-' || ch == u'*')
		&& OnlySpaces(text.mid(end, line.end - end))) {
		apply(Kind::Rule, line.end);
	} else if (length >= 3 && (ch == u'`' || ch == u'~')
		&& (ch != u'`' || !text.mid(end, line.end - end).contains(ch))) {
		apply(Kind::Fence, end, length);
	} else if (ch == u'#' && length <= 6 && space) {
		apply(Kind::Heading, end + 1, length);
	} else if (space && length == 1) {
		if (ch == u'-' || ch == u'*' || ch == u'+') {
			apply(Kind::Bullet, end + 1);
		} else if (ch == u'>') {
			apply(Kind::Quote, end + 1);
		}
	}
	if (ch >= u'0' && ch <= u'9') {
		end = start;
		while (end < line.end && text[end] >= u'0' && text[end] <= u'9') {
			++end;
		}
		if (end + 1 < line.end && (text[end] == u'.' || text[end] == u')')
			&& IsSpace(text[end + 1])) {
			auto ok = false;
			const auto number = text.mid(start, end - start).toInt(&ok);
			if (ok) {
				apply(Kind::Ordered, end + 2, number);
			}
		}
	}
	return result;
}

size_t Formatter::opaqueEnd(std::span<const Range> lines, size_t first) const {
	auto next = first;
	do {
		const auto line = lines[next];
		const auto block = Overlapping(_opaque, { line.from, line.end + 1 });
		if (!block) {
			break;
		}
		++next;
		while (next < lines.size() && lines[next].from < block->end) {
			++next;
		}
		if (next == lines.size() || lines[next - 1].end >= block->end) {
			break;
		}
	} while (next < lines.size());
	return next;
}

size_t Formatter::list(std::span<const Range> lines, Marker first, int depth) {
	const auto ordered = (first.kind == Kind::Ordered);
	_html.append(ordered
		? u"<ol start=\"%1\">"_q.arg(first.number)
		: u"<ul>"_q);
	auto index = size_t(0);
	for (auto current = first; index < lines.size();) {
		if (current.kind != first.kind || current.indent != first.indent) {
			break;
		}
		const auto start = index++;
		const auto firstLine = Range{ current.content, lines[start].end };
		index = std::max(index, opaqueEnd(lines, start));
		while (index < lines.size()) {
			auto next = index;
			while (next < lines.size() && marker(lines[next]).kind == Kind::Blank) {
				++next;
			}
			if (next == lines.size() || marker(lines[next]).indent <= first.indent) {
				break;
			}
			index = std::max(next + 1, opaqueEnd(lines, next));
		}
		auto item = std::vector<Range>(lines.begin() + start, lines.begin() + index);
		item.front() = firstLine;
		const auto tight = std::none_of(item.begin() + 1, item.end(), [&](Range line) {
			return marker(line).kind == Kind::Blank;
		});
		_html.append(u"<li>");
		blocks(item, depth + 1, tight);
		_html.append(u"</li>");
		auto next = index;
		while (next < lines.size() && marker(lines[next]).kind == Kind::Blank) {
			++next;
		}
		if (next == lines.size()) {
			break;
		}
		current = marker(lines[next]);
		if (current.kind == first.kind && current.indent == first.indent) {
			index = next;
		} else {
			break;
		}
	}
	_html.append(ordered ? u"</ol>" : u"</ul>");
	return index;
}

size_t Formatter::quote(std::span<const Range> lines, int depth) {
	auto contents = std::vector<Range>();
	for (const auto line : lines) {
		const auto prefix = marker(line);
		if (prefix.kind != Kind::Quote) {
			break;
		}
		contents.push_back({ prefix.content, line.end });
	}
	_html.append(u"<blockquote>");
	blocks(contents, depth + 1);
	_html.append(u"</blockquote>");
	return contents.size();
}

size_t Formatter::fence(std::span<const Range> lines, Marker first) {
	const auto text = QStringView(_text.rich.text);
	_html.append(u"<pre><code>");
	auto i = size_t(1);
	for (; i < lines.size(); ++i) {
		const auto line = lines[i];
		const auto close = marker(line);
		if (close.kind == Kind::Fence
			&& close.character == first.character
			&& close.number >= first.number
			&& OnlySpaces(text.mid(close.content, line.end - close.content))) {
			++i;
			break;
		}
		auto from = line.from;
		for (auto column = 0; from < line.end && IsSpace(text[from]); ++from) {
			column = AdvanceColumn(column, text[from]);
			if (column > first.indent) {
				break;
			}
		}
		_html.append(TextUtilities::EscapeForHtml(text.mid(from, line.end - from)));
		if (i + 1 < lines.size() || from < line.end) {
			_html.append(u'\n');
		}
	}
	_html.append(u"</code></pre>");
	return i;
}

void Formatter::blocks(std::span<const Range> lines, int depth, bool tight) {
	if (depth == kMaxDepth) {
		literal(lines);
		return;
	}
	for (auto i = size_t(0); i < lines.size();) {
		const auto line = lines[i];
		const auto prefix = marker(line);
		if (IsList(prefix.kind)) {
			i += list(lines.subspan(i), prefix, depth);
		} else if (prefix.kind == Kind::Quote) {
			i += quote(lines.subspan(i), depth);
		} else if (const auto end = opaqueEnd(lines, i); end != i) {
			literal(lines.subspan(i, end - i));
			i = end;
		} else if (prefix.kind == Kind::Heading) {
			const auto level = QString::number(prefix.number);
			_html.append(u"<h"_q + level + u'>');
			inlineText({ prefix.content, line.end });
			_html.append(u"</h"_q + level + u'>');
			++i;
		} else if (prefix.kind == Kind::Rule) {
			_html.append(u"<hr>");
			++i;
		} else if (prefix.kind == Kind::Fence) {
			i += fence(lines.subspan(i), prefix);
		} else if (prefix.kind == Kind::Blank) {
			++i;
		} else {
			const auto from = i++;
			while (i < lines.size() && marker(lines[i]).kind == Kind::Text
				&& opaqueEnd(lines, i) == i) {
				++i;
			}
			if (!tight) {
				_html.append(u"<p>");
			}
			literal(lines.subspan(from, i - from));
			if (!tight) {
				_html.append(u"</p>");
			}
		}
	}
}

void Formatter::literal(std::span<const Range> lines) {
	const auto text = QStringView(_text.rich.text);
	for (auto i = size_t(0); i < lines.size();) {
		const auto from = lines[i].from;
		auto end = lines[i++].end;
		while (i < lines.size()) {
			const auto gap = text.mid(end, lines[i].from - end);
			if (gap != u"\n" && gap != u"\r" && gap != u"\r\n") {
				break;
			}
			end = lines[i++].end;
		}
		inlineText({ from, end });
		if (i < lines.size()) {
			_html.append(u"<br>");
		}
	}
}

void Formatter::inlineText(Range range) {
	if (range.from == range.end) {
		return;
	}
	auto fragment = TextForMimeData::Simple(_text.rich.text.mid(
		range.from,
		range.end - range.from));
	std::erase_if(_active, [&](const EntityInText *entity) {
		return entity->offset() + entity->length() <= range.from;
	});
	for (; _entity < _entities.size() && _entities[_entity]->offset() < range.end;
		++_entity) {
		const auto entity = _entities[_entity];
		if (entity->offset() + entity->length() > range.from) {
			_active.push_back(entity);
		}
	}
	for (const auto entity : _active) {
		auto clipped = *entity;
		clipped.shiftLeft(range.from);
		clipped.updateTextEnd(range.end - range.from);
		fragment.rich.entities.push_back(std::move(clipped));
	}
	const auto html = TextUtilities::TextForMimeDataToHtml(fragment);
	_html.append(PreserveSpacing(HtmlBody(html)));
}

} // namespace

QString MessageClipboardHtml(
		const TextForMimeData &text,
		bool markdownStructure) {
	if (text.rich.text.isEmpty()) {
		return QString();
	} else if (markdownStructure) {
		return Formatter(text).render();
	}
	const auto html = TextUtilities::TextForMimeDataToHtml(text);
	return kHtmlStart.toString() + PreserveSpacing(HtmlBody(html)) + kHtmlEnd;
}

std::unique_ptr<QMimeData> MessageClipboardMimeData(
		const TextForMimeData &text,
		bool markdownStructure) {
	auto data = TextUtilities::MimeDataFromText(text);
	if (data && data->hasHtml()) {
		data->setHtml(markdownStructure
			? MessageClipboardHtml(text, true)
			: kHtmlStart.toString() + PreserveSpacing(HtmlBody(data->html())) + kHtmlEnd);
	}
	return data;
}

} // namespace Purple
