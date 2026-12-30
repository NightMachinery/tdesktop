// Compares runs that Ui::Text::ShapeItem() copies from its cache with what Qt
// shapes from scratch, field by field, for random text in several scripts.
#include "ui/text/text_shape_cache.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QRandomGenerator>
#include <QtGui/QGuiApplication>
#include <private/qfontengine_p.h>
#include <private/qtextengine_p.h>

#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

auto Checks = 0;
auto Failures = 0;
auto Random = QRandomGenerator(20261230);

void Check(bool passed, const char *what, const QString &text) {
	++Checks;
	if (!passed && ++Failures <= 20) {
		std::printf("FAIL %s: %s\n", what, text.toUtf8().constData());
	}
}

[[nodiscard]] bool SameRun(QTextEngine &a, QTextEngine &b, int item) {
	const auto &x = a.layoutData->items[item];
	const auto &y = b.layoutData->items[item];
	if (x.num_glyphs != y.num_glyphs
		|| x.ascent != y.ascent
		|| x.descent != y.descent
		|| x.leading != y.leading
		|| x.width != y.width
		|| x.glyph_data_offset != y.glyph_data_offset
		|| a.layoutData->used != b.layoutData->used) {
		return false;
	}
	if (!x.num_glyphs) {
		// A tab has no glyphs, and the memory for clusters may not be there.
		return !a.layoutData->logClustersPtr
			== !b.layoutData->logClustersPtr;
	}
	const auto length = a.length(item);
	if (std::memcmp(
			a.logClusters(&x),
			b.logClusters(&y),
			length * sizeof(unsigned short))) {
		return false;
	}
	const auto g = a.shapedGlyphs(&x);
	const auto h = b.shapedGlyphs(&y);
	for (auto i = 0; i != x.num_glyphs; ++i) {
		const auto &p = g.attributes[i];
		const auto &q = h.attributes[i];
		if (g.glyphs[i] != h.glyphs[i]
			|| g.advances[i] != h.advances[i]
			|| g.offsets[i].x != h.offsets[i].x
			|| g.offsets[i].y != h.offsets[i].y
			|| g.effectiveAdvance(i) != h.effectiveAdvance(i)
			|| p.clusterStart != q.clusterStart
			|| p.dontPrint != q.dontPrint
			|| p.justification != q.justification) {
			return false;
		}
	}
	return true;
}

void SplitRun(QTextEngine &engine, int at) {
	auto &items = engine.layoutData->items;
	for (auto i = 0; i != int(items.size()); ++i) {
		const auto from = items[i].position;
		if (at == from || engine.layoutData->string[at].isLowSurrogate()) {
			return;
		} else if (at > from && at < from + engine.length(i)) {
			items.insert(i + 1, QScriptItem(at, items[i].analysis));
			return;
		}
	}
}

// Shapes some of the items, in the order given, and compares each.
void Compare(const QString &text, const QFont &font, bool attributes) {
	QStackTextEngine cached(text, font);
	QStackTextEngine plain(text, font);
	cached.itemize();
	plain.itemize();
	if (text.size() > 1 && Random.bounded(2)) {
		// A link or bold letters begin a run in the middle of a word.
		const auto at = 1 + Random.bounded(int(text.size()) - 1);
		SplitRun(cached, at);
		SplitRun(plain, at);
	}
	if (attributes) {
		(void)cached.attributes();
		(void)plain.attributes();
	}
	const auto count = int(plain.layoutData->items.size());
	const auto start = count ? Random.bounded(count) : 0;
	for (auto i = 0; i != count; ++i) {
		const auto item = (start + i) % count;
		Ui::Text::ShapeItem(cached, item);
		plain.shape(item);
		Check(SameRun(cached, plain, item), "run differs", text);
	}
	// Drawing asks for both of these after everything was shaped.
	Check(
		!std::memcmp(
			cached.attributes(),
			plain.attributes(),
			text.size() * sizeof(QCharAttributes)),
		"attributes differ",
		text);
	for (auto i = 0; i != count; ++i) {
		Check(SameRun(cached, plain, i), "run moved", text);
	}
}

[[nodiscard]] QString RandomText(const QStringList &words, int count) {
	auto result = QString();
	for (auto i = 0; i != count; ++i) {
		result += words[Random.bounded(words.size())];
		if (Random.bounded(4)) {
			result += ' ';
		}
	}
	return result;
}

} // namespace

int main(int argc, char *argv[]) {
	QGuiApplication application(argc, argv);

	const auto words = QStringList{
		u"office"_s, u"AVATAR"_s, u"fi"_s, u"To."_s, u"x\u0301y"_s,
		u"سلام"_s, u"می\u200cروم"_s, u"لا"_s, u"کتاب‌ها"_s, u"۱۲۳"_s,
		u"שלום"_s, u"नमस्ते"_s, u"क्षि"_s, u"漢字"_s, u"かな"_s, u"한국어"_s,
		u"ไทย"_s, u"привет"_s, u"😀"_s, u"👩‍👩‍👧"_s, u"🇩🇪"_s, u"\u00AD"_s,
		u"\u2066a\u2069"_s, u"\t"_s, u"…"_s, u"123,45"_s, u"\u202Fq"_s,
	};
	auto fonts = std::vector<QFont>();
	for (const auto family : { ".AppleSystemUIFont", "Helvetica", "Menlo" }) {
		for (const auto size : { 13, 15 }) {
			auto font = QFont(QString::fromLatin1(family));
			font.setPixelSize(size);
			fonts.push_back(font);
			font.setWeight(QFont::DemiBold);
			fonts.push_back(font);
			font.setUnderline(true);
			fonts.push_back(font);
		}
	}
	auto spaced = fonts.front();
	spaced.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
	fonts.push_back(spaced);
	spaced.setWordSpacing(4);
	spaced.setKerning(false);
	fonts.push_back(spaced);

	// The same few lines again and again, as animation does it, so that most
	// come from the cache, plus enough new ones for entries to be dropped.
	auto lines = QStringList();
	for (auto i = 0; i != 12; ++i) {
		lines.push_back(RandomText(words, 1 + i % 12));
	}
	for (auto i = 0; i != 12000; ++i) {
		const auto fresh = !(i % 5);
		const auto text = fresh
			? RandomText(words, 1 + i % 9)
			: lines[Random.bounded(lines.size())];
		const auto &font = fonts[Random.bounded(
			int(fresh ? fonts.size() : 3))];
		Compare(text, font, i % 2);
	}

	// The same letters next to other neighbours join differently.
	for (const auto &text : {
		u"سلام"_s, u"سلامت"_s, u"بسلام"_s, u"ب سلام"_s, u"a سلام b"_s }) {
		for (auto i = 0; i != 3; ++i) {
			Compare(text, fonts.front(), false);
		}
	}

	// Fonts that share an engine and differ in what is added to the glyphs.
	for (auto i = 0; i != 3; ++i) {
		for (const auto &font : fonts) {
			Compare(u"one two"_s, font, false);
		}
	}

	// Long runs and lines that outgrow the memory of the engine.
	for (const auto count : { 30, 60, 200, 900 }) {
		const auto text = RandomText(words, count);
		const auto plain = QString(count * 5, 'w');
		for (auto i = 0; i != 3; ++i) {
			Compare(text, fonts.front(), i % 2);
			Compare(plain, fonts.front(), i % 2);
		}
	}
	Compare(QString(), fonts.front(), false);

	const auto stats = Ui::Text::ShapeCacheStatsForTest();
	Check(stats.hits > stats.misses, "mostly from the cache", QString());
	Check(stats.entries <= 1024, "bounded", QString());

	// The cache has no lock, so other threads must not touch it.
	std::thread([&] {
		Compare(u"another thread"_s, fonts.front(), false);
	}).join();
	const auto after = Ui::Text::ShapeCacheStatsForTest();
	Check(
		(after.hits == stats.hits) && (after.misses == stats.misses),
		"only on the main thread",
		QString());

	const auto line = u"Someone: how about سلام then, see you at ten"_s;
	const auto time = [&](bool cached) {
		auto timer = QElapsedTimer();
		timer.start();
		for (auto i = 0; i != 5000; ++i) {
			QStackTextEngine engine(line, fonts.front());
			engine.itemize();
			for (auto j = 0; j != int(engine.layoutData->items.size()); ++j) {
				if (cached) {
					Ui::Text::ShapeItem(engine, j);
				} else {
					engine.shape(j);
				}
			}
		}
		return timer.nsecsElapsed() / 5000. / 1000.;
	};
	const auto plain = time(false);
	const auto fast = time(true);
	std::printf(
		"%d checks, %d failures, %d hits, %d misses, %d entries, "
		"a line: %.1f us shaped, %.1f us copied\n",
		Checks, Failures, stats.hits, stats.misses, stats.entries, plain, fast);
	return Failures ? 1 : 0;
}
