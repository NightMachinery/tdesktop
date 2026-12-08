#include "purple/purple_call_collage_layout.h"
#include "purple/purple_call_snapshot_input.h"
#include "purple/purple_call_snapshot_name.h"
#include "purple/purple_call_snapshot_render.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {

using namespace Purple::CallSnapshot;

void Check(bool ok, const char *expression, int line) {
	if (!ok) {
		std::fprintf(stderr, "Line %d: %s\n", line, expression);
		std::exit(1);
	}
}

#define CHECK(...) Check(bool(__VA_ARGS__), #__VA_ARGS__, __LINE__)

double CheckLayout(const std::vector<Tile> &tiles, const Layout &layout) {
	CHECK(layout.tiles.size() == tiles.size());
	CHECK(std::max(layout.size.width(), layout.size.height()) <= 4096);
	const auto canvas = QRect(QPoint(), layout.size);
	const auto content = canvas.adjusted(layout.gap, layout.gap, -layout.gap, -layout.gap);
	auto smallest = canvas.width() * canvas.height();
	auto largest = 0;
	auto gapSeen = false;
	for (auto i = size_t(0); i != tiles.size(); ++i) {
		const auto &rect = layout.tiles[i];
		const auto size = tiles[i].size;
		CHECK(!rect.isEmpty());
		CHECK(content.contains(rect));
		const auto error = std::abs(rect.width() * double(size.height())
			- rect.height() * double(size.width()));
		CHECK(error <= size.width() + size.height());
		const auto area = rect.width() * rect.height();
		smallest = std::min(smallest, area);
		largest = std::max(largest, area);
		for (auto j = size_t(0); j < i; ++j) {
			const auto &other = layout.tiles[j];
			CHECK(!rect.intersects(other));
			const auto across = std::max(rect.left(), other.left())
				- std::min(rect.right(), other.right()) - 1;
			const auto down = std::max(rect.top(), other.top())
				- std::min(rect.bottom(), other.bottom()) - 1;
			if (across < 0 || down < 0) {
				CHECK(std::max(across, down) >= layout.gap);
				gapSeen = gapSeen || (std::max(across, down) == layout.gap);
			}
		}
	}
	CHECK(tiles.size() <= 1 || gapSeen);
	const auto repeated = Arrange(tiles);
	CHECK(repeated.size == layout.size);
	CHECK(repeated.tiles == layout.tiles);
	CHECK(repeated.gap == layout.gap);
	return double(largest) / smallest;
}

void LayoutCases() {
	const auto landscape = Tile{ QSize(1280, 720) };
	const auto portrait = Tile{ QSize(720, 1280) };
	const auto standard = Tile{ QSize(960, 720) };
	const auto tall = Tile{ QSize(720, 960) };
	const auto small = Tile{ QSize(640, 360) };
	const std::vector<std::vector<Tile>> sets{
		{ landscape },
		{ landscape, portrait },
		{ landscape, portrait, standard },
		{ landscape, portrait, landscape, tall },
		{ landscape, portrait, standard, landscape, portrait, { QSize(1920, 1200), true } },
		{ landscape, portrait, standard, landscape, portrait,
			landscape, tall, small, { QSize(1920, 1080), true } },
	};
	const auto expected = std::array{ 1.78, 2.37, 1.33, 2.23, 1.21, 1.69 };
	CHECK(Arrange({}).tiles.empty());
	for (auto i = size_t(0); i != sets.size(); ++i) {
		const auto layout = Arrange(sets[i]);
		const auto fairness = CheckLayout(sets[i], layout);
		const auto aspect = double(layout.size.width() - 2 * layout.gap)
			/ (layout.size.height() - 2 * layout.gap);
		CHECK(std::abs(aspect - expected[i]) < 0.007);
		CHECK(fairness <= ((i == 1) ? 3.2 : 2.5));
	}
	const auto single = Arrange(sets.front());
	CHECK(single.tiles.front() == QRect(QPoint(), landscape.size));
	CHECK(single.size == landscape.size);
	CHECK(Arrange({ { QSize(7680, 4320) } }).size == QSize(4096, 2304));

	auto random = std::mt19937(1107);
	for (auto trial = 0; trial != 30; ++trial) {
		auto sizes = std::uniform_int_distribution<>(240, 1920);
		auto tiles = std::vector<Tile>(2 + random() % 9);
		for (auto &tile : tiles) {
			tile.size = QSize(sizes(random), sizes(random));
		}
		CheckLayout(tiles, Arrange(tiles));
	}
	const auto mixed = std::array{ landscape, portrait, standard, small };
	auto large = std::vector<Tile>();
	for (auto i = 0; i != 20; ++i) {
		large.push_back(mixed[i % mixed.size()]);
	}
	const auto before = std::chrono::steady_clock::now();
	CheckLayout({ large.begin(), large.begin() + 11 },
		Arrange({ large.begin(), large.begin() + 11 }));
	const auto layout = Arrange(large);
	CHECK(CheckLayout(large, layout) < 3.3);
	const auto aspect = double(layout.size.width() - 2 * layout.gap)
		/ (layout.size.height() - 2 * layout.gap);
	CHECK(std::abs(aspect - 1.37) < 0.01);
	CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(2));
}

void InputCases() {
	CHECK(TakesCallKey(true, true, false, false, false, false));
	CHECK(!TakesCallKey(false, true, false, false, false, false));
	CHECK(!TakesCallKey(true, false, false, false, false, false));
	CHECK(!TakesCallKey(true, true, true, false, false, false));
	CHECK(!TakesCallKey(true, true, false, true, false, false));
	CHECK(!TakesCallKey(true, true, false, false, true, false));
	CHECK(!TakesCallKey(true, true, false, false, false, true));
	CHECK(ChooseBoost(0, 0, 0, 0) == BoostQuality::None);
	CHECK(ChooseBoost(4, 4, 0, 0) == BoostQuality::Full);
	CHECK(ChooseBoost(4, 4, 4, 0) == BoostQuality::Medium);
	CHECK(ChooseBoost(5, 5, 0, 0) == BoostQuality::Medium);
	CHECK(ChooseBoost(16, 16, 0, 0) == BoostQuality::Medium);
	CHECK(ChooseBoost(17, 17, 0, 0) == BoostQuality::None);
	CHECK(ChooseBoost(15, 14, 0, 4) == BoostQuality::None);
	CHECK(ChooseBoost(13, 12, 0, 4) == BoostQuality::Medium);
	const auto before = std::array{ QSize(320, 180), QSize(180, 320), QSize() };
	CHECK(!QualityImproved(before, before));
	CHECK(!QualityImproved(before, std::array{ QSize(160, 90), QSize(320, 180), QSize() }));
	CHECK(QualityImproved(before, std::array{ QSize(640, 360), QSize(180, 320), QSize() }));
	CHECK(QualityImproved(before, std::array{ QSize(320, 180), QSize(180, 320), QSize(320, 180) }));
	CHECK(FrameReadFor(false, false) == FrameRead::None);
	CHECK(FrameReadFor(false, true) == FrameRead::Yuv);
	CHECK(FrameReadFor(true, false) == FrameRead::Argb);
	CHECK(FrameReadFor(true, true) == FrameRead::Argb);
}

void RenderCases(const QString &shots) {
	const auto evening = QDateTime(QDate(2026, 12, 7), QTime(14, 3, 22));
	const auto unused = [](const QString &) { return false; };
	CHECK(SnapshotNames(evening, false, false, unused).best
		== QStringLiteral("Call 2026-12-07 at 14.03.22.jpg"));
	CHECK(SnapshotNames(evening, true, false, unused).best
		== QStringLiteral("Call 2026-12-07 at 14.03.22.png"));
	const auto pair = SnapshotNames(evening, true, true, [](const QString &name) {
		return name.endsWith(QStringLiteral("22 best.png"));
	});
	CHECK(pair.instant == QStringLiteral("Call 2026-12-07 at 14.03.22 (2) instant.png"));
	CHECK(pair.best == QStringLiteral("Call 2026-12-07 at 14.03.22 (2) best.png"));

	const auto background = QColor(26, 32, 38);
	auto red = QImage(320, 180, QImage::Format_RGB32);
	red.fill(QColor(192, 52, 45));
	auto blue = QImage(320, 180, QImage::Format_RGB32);
	blue.fill(QColor(47, 105, 174));
	{
		auto painter = QPainter(&blue);
		painter.fillRect(QRect(24, 20, 66, 54), Qt::white);
	}
	auto yuv = Frame{
		.yuvSize = QSize(240, 180),
		.planes = { QByteArray(240 * 180 + 64, char(145)),
			QByteArray(120 * 90 + 64, char(54)),
			QByteArray(120 * 90 + 64, char(34)) },
		.strides = { 240, 120, 120 },
	};
	auto frames = std::vector<Frame>{
		{ .image = red },
		{ .image = blue, .rotation = 90 },
		yuv,
	};
	const auto layout = Arrange({
		{ QSize(320, 180) }, { QSize(180, 320) }, { QSize(240, 180) },
	});
	const auto result = Compose(frames, background);
	CHECK(result.tiles == 3);
	CHECK(result.image.size() == layout.size);
	CHECK(result.image.pixelColor(QPoint()) == background);
	CHECK(result.image.pixelColor(layout.tiles[0].center()) == red.pixelColor(red.rect().center()));
	CHECK(result.image.pixelColor(layout.tiles[1].center()) == blue.pixelColor(blue.rect().center()));
	const auto portrait = layout.tiles[1];
	const auto marker = QPoint(
		portrait.left() + portrait.width() * 133 / 180,
		portrait.top() + portrait.height() * 55 / 320);
	CHECK(result.image.pixelColor(marker) == QColor(Qt::white));
	const auto green = result.image.pixelColor(layout.tiles[2].center());
	CHECK(green.green() > 245 && green.red() < 12 && green.blue() < 12);

	auto folder = QTemporaryDir();
	CHECK(folder.isValid());
	const auto first = Save(result.image, {}, folder.path(), true, evening);
	const auto second = Save(red, {}, folder.path(), true, evening);
	const auto jpeg = Save(result.image, {}, folder.path(), false, evening);
	CHECK(first.instant.isEmpty());
	CHECK(first.best.endsWith(SnapshotNames(evening, true, false, unused).best));
	CHECK(second.best.endsWith(QStringLiteral(" (2).png")));
	CHECK(jpeg.best.endsWith(QStringLiteral(".jpg")));
	CHECK(QImage(first.best) == result.image);
	CHECK(QImage(second.best) == red);
	CHECK(QImage(jpeg.best).size() == result.image.size());
	CHECK(Save(red, {}, first.best, true, evening).best.isEmpty());
	const auto savedPair = Save(result.image, red, folder.path(), true, evening);
	const auto pairCollision = Save(result.image, red, folder.path(), true, evening);
	CHECK(savedPair.instant.endsWith(QStringLiteral(" instant.png")));
	CHECK(savedPair.best.endsWith(QStringLiteral(" best.png")));
	CHECK(QImage(savedPair.instant) == red);
	CHECK(QImage(savedPair.best) == result.image);
	CHECK(pairCollision.instant.endsWith(QStringLiteral(" (2) instant.png")));
	CHECK(pairCollision.best.endsWith(QStringLiteral(" (2) best.png")));

	frames[0].label = QStringLiteral("Camera");
	frames[1].label = QStringLiteral("دوربین عمودی");
	frames[2].label = QStringLiteral("YUV");
	frames[0].requestedHeight = 360;
	frames[1].requestedHeight = 180;
	frames[2].requestedHeight = 180;
	const auto labeled = Compose(std::move(frames), background);
	CHECK(labeled.smallTiles == 1);
	CHECK(labeled.image != result.image);
	const auto dir = QDir(shots);
	CHECK(QDir().mkpath(dir.absolutePath()));
	CHECK(result.image.save(dir.filePath(QStringLiteral("collage.png"))));
	CHECK(labeled.image.save(dir.filePath(QStringLiteral("collage-labeled.png"))));
}

} // namespace

int main(int argc, char **argv) {
	const auto app = QGuiApplication(argc, argv);
	LayoutCases();
	InputCases();
	RenderCases(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::currentPath());
	std::puts("Call collage checks passed.");
}
