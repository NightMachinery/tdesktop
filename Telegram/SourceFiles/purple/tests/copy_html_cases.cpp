#include "purple/purple_clipboard_html.h"

#include "crl/crl_on_main.h"
#include "ui/integration.h"
#include "ui/text/text_entity.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMimeData>

#include <iostream>

namespace crl {

rpl::producer<> on_main_update_requests() {
	return rpl::never<>();
}

} // namespace crl

namespace {

class Integration final : public Ui::Integration {
public:
	void postponeCall(FnMut<void()> &&) override {}
	void registerLeaveSubscription(not_null<QWidget*>) override {}
	void unregisterLeaveSubscription(not_null<QWidget*>) override {}
	QString emojiCacheFolder() override { return {}; }
	QString fontsCacheFolder() override { return {}; }
	QString openglCheckFilePath() override { return {}; }
	QString angleBackendFilePath() override { return {}; }
	void touchCounterIncrement() override {}
	int touchCounterNow() override { return 0; }

};

TextForMimeData Fixture() {
	auto text = TextForMimeData::Simple(u"Opening paragraph.\n\n"
		"### Export notes\n\n"
		"1. First item uses bold and code.\n"
		"   * Nested bullet with link and spoiler.\n"
		"     1. Deeper ordered item\n"
		"   + Another bullet\n"
		"2. Second item\n\n"
		"> Quoted **literal** text\n"
		"> > Nested quote\n\n"
		"~~~\n  <typed code>\n~~~\n\n"
		"# متن نمونه\n  این یک آزمون است\n\n"
		"---\n\n"
		"*(the trailing literal)*"_q);
	const auto add = [&](EntityType type, QStringView contents, QString data = {}) {
		const auto offset = int(text.rich.text.indexOf(contents));
		text.rich.entities.push_back(EntityInText(type, offset, int(contents.size()), data));
	};
	add(EntityType::Bold, u"bold");
	add(EntityType::Code, u"code");
	add(EntityType::CustomUrl, u"link", u"https://example.org/"_q);
	add(EntityType::Spoiler, u"spoiler");
	add(EntityType::Pre, u"# متن نمونه\n  این یک آزمون است");
	text.expanded.replace(u"with link"_q, u"with link (https://example.org/)"_q);
	return text;
}

} // namespace

int main(int argc, char **argv) {
	auto app = QCoreApplication(argc, argv);
	auto integration = Integration();
	Ui::Integration::Set(&integration);
	const auto fixture = Fixture();
	const auto html = Purple::MessageClipboardHtml(fixture, true);
	const auto plain = TextForMimeData::Simple(
		u"  A  B\tC\nD  E  F\n#hashtag and a * or # mid-line"_q);
	if (app.arguments().contains(u"--sample"_q)) {
		std::cout << html.toUtf8().constData();
		return 0;
	} else if (app.arguments().contains(u"--spacing"_q)) {
		std::cout << Purple::MessageClipboardHtml(plain, false).toUtf8().constData();
		return 0;
	}

	auto checks = 0;
	auto failures = 0;
	const auto expect = [&](bool passed, const char *name) {
		++checks;
		if (!passed) {
			++failures;
			std::cerr << name << '\n';
		}
	};
	expect(html.contains(u"<p>Opening paragraph.</p><h3>Export notes</h3>"_q),
		"paragraph and heading");
	expect(html.contains(u"<ol start=\"1\"><li>First item uses <b>bold</b> and <code>code</code>.<ul><li>"_q),
		"ordered list and nested bullet preserve rich text");
	expect(html.contains(u"<ol start=\"1\"><li>Deeper ordered item</li></ol></li><li>Another bullet"_q),
		"third list level and mixed bullet markers");
	expect(html.contains(u"</ul></li><li>Second item</li></ol>"_q),
		"return from nested list to original ordered list");
	expect(html.contains(u"<a href=\"https://example.org/\">link</a> and <tg-spoiler>spoiler</tg-spoiler>"_q),
		"links and spoilers retained");
	expect(html.contains(u"<blockquote><p>Quoted **literal** text</p><blockquote>"_q),
		"nested quotes and literal asterisks");
	expect(html.contains(u"<pre><code>  &lt;typed code&gt;\n</code></pre>"_q),
		"fenced code escaped and literal");
	expect(html.contains(u"<pre># متن نمونه\n  این یک آزمون است</pre>"_q),
		"real Pre stays preformatted and shields heading marker");
	expect(html.contains(u"<hr><p>*(the trailing literal)*</p>"_q),
		"rule and trailing literal prose");

	const auto onlySpacing = Purple::MessageClipboardHtml(plain, false);
	expect(onlySpacing.contains(u"&nbsp;&nbsp;A&nbsp;&nbsp;B&nbsp;&nbsp;C"_q),
		"leading spaces, repeated spaces and a tab to the next stop");
	expect(onlySpacing.contains(u"D&nbsp;&nbsp;E&nbsp;&nbsp;F"_q),
		"aligned columns");
	expect(Purple::MessageClipboardHtml(plain, true).contains(
		u"#hashtag and a * or # mid-line"_q), "hashtag and inline markers are literal");
	expect(Purple::MessageClipboardHtml(TextForMimeData::Simple(u"a\n\nb"_q), true)
		.contains(u"<p>a</p><p>b</p>"_q), "blank line separates paragraphs");

	const auto disabled = Purple::MessageClipboardHtml(fixture, false);
	expect(disabled.contains(u"### Export notes"_q)
		&& disabled.contains(u"1. First item uses <b>bold</b>"_q)
		&& disabled.contains(u"&nbsp;&nbsp;&nbsp;* Nested bullet"_q)
		&& !disabled.contains(u"<ol"_q), "setting off keeps markers and spaces");
	const auto one = [](QString text) {
		return Purple::MessageClipboardHtml(TextForMimeData::Simple(text), true);
	};
	expect(one(u"4) Starts at four\n5) Next"_q).contains(u"<ol start=\"4\">"_q),
		"parenthesized ordered markers and nondefault start");
	expect(one(u"***\r\n# Heading\r\n```\r\nline\r\n```"_q).contains(
		u"<hr><h1>Heading</h1><pre><code>line\n</code></pre>"_q),
		"CRLF, asterisk rule and backtick fence");
	expect(one(u"- Parent\n  - Child\n    - Grandchild\n  - Next child\n- Next parent"_q)
		.contains(u"</ul></li><li>Next child</li></ul></li><li>Next parent"_q),
		"multiple levels unwind cleanly");
	const auto realCode = TextForMimeData::Rich({ u"# protected"_q, {
		EntityInText(EntityType::Code, 0, 11),
	} });
	expect(Purple::MessageClipboardHtml(realCode, true).contains(
		u"<p><code># protected</code></p>"_q), "real inline Code shields marker");
	const auto spaceAcrossTags = TextForMimeData::Rich({ u"a  b"_q, {
		EntityInText(EntityType::Bold, 0, 2),
	} });
	expect(Purple::MessageClipboardHtml(spaceAcrossTags, false).contains(
		u"<b>a&nbsp;</b>&nbsp;b"_q), "space run spans an inline tag boundary");
	const auto empty = Purple::MessageClipboardMimeData(TextForMimeData(), true);
	expect(!empty, "empty text produces no MIME data");
	const auto stock = TextUtilities::MimeDataFromText(fixture);
	for (const auto structure : { false, true }) {
		const auto message = Purple::MessageClipboardMimeData(fixture, structure);
		expect(stock->formats() == message->formats(), "same clipboard format list");
		for (const auto &format : stock->formats()) {
			if (format != u"text/html"_q) {
				expect(stock->data(format) == message->data(format),
					"non-HTML MIME bytes match stock");
			}
		}
	}
	std::cout << checks - failures << '/' << checks << " passed\n";
	return failures ? 1 : 0;
}
