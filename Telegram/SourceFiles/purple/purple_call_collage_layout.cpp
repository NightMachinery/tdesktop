#include "purple/purple_call_collage_layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Purple::CallSnapshot {
namespace {

constexpr auto kGap = 0.012;
constexpr auto kMaxEdge = 4096;
constexpr auto kMaxExhaustiveTiles = 10;
constexpr auto kMaxStack = 3;

using Rows = std::vector<std::vector<int>>;

struct Geometry {
	std::vector<QRectF> tiles;
	QSizeF size;
};

bool Place(
		const Rows &rows,
		const std::vector<int> &order,
		const std::vector<double> &ratios,
		bool columns,
		double gap,
		Geometry &geometry) {
	auto cross = 0.;
	auto next = 0;
	for (const auto &row : rows) {
		auto span = 1. - gap * (row.size() - 1);
		auto inverseSum = 0.;
		auto first = next;
		for (const auto count : row) {
			const auto sum = std::accumulate(
				ratios.begin() + first, ratios.begin() + first + count, 0.);
			span += gap * (count - 1) / sum;
			inverseSum += 1. / sum;
			first += count;
		}
		const auto height = span / inverseSum;
		auto along = 0.;
		for (const auto count : row) {
			const auto sum = std::accumulate(
				ratios.begin() + next, ratios.begin() + next + count, 0.);
			const auto width = (height - gap * (count - 1)) / sum;
			if (width <= 0.) {
				return false;
			}
			auto stacked = cross;
			for (auto i = 0; i != count; ++i, ++next) {
				const auto part = width * ratios[next];
				geometry.tiles[order[next]] = columns
					? QRectF(stacked, along, part, width)
					: QRectF(along, stacked, width, part);
				stacked += part + gap;
			}
			along += width + gap;
		}
		cross += height + gap;
	}
	cross -= gap;
	geometry.size = columns ? QSizeF(cross, 1.) : QSizeF(1., cross);
	return true;
}

double Score(const Geometry &geometry, bool reordered, bool columns) {
	auto minimumArea = std::numeric_limits<double>::infinity();
	auto maximumArea = 0.;
	for (const auto &tile : geometry.tiles) {
		const auto area = tile.width() * tile.height();
		minimumArea = std::min(minimumArea, area);
		maximumArea = std::max(maximumArea, area);
	}
	const auto width = geometry.size.width();
	const auto height = geometry.size.height();
	const auto aspect = (width + 2. * kGap) / (height + 2. * kGap);
	const auto outside = aspect / std::clamp(aspect, 0.9, 2.);
	return std::log(maximumArea / minimumArea)
		+ 3. * std::abs(std::log(outside))
		+ 0.15 * std::abs(std::log(aspect / 1.5))
		+ (reordered ? 0.02 : 0.)
		+ (columns ? 0.01 : 0.);
}

void FindStacks(int left, Rows &rows, const auto &evaluate) {
	if (!left) {
		evaluate(rows);
		return;
	}
	if (rows.back().back() < kMaxStack) {
		++rows.back().back();
		FindStacks(left - 1, rows, evaluate);
		--rows.back().back();
	}
	rows.back().push_back(1);
	FindStacks(left - 1, rows, evaluate);
	rows.back().pop_back();
	rows.push_back({ 1 });
	FindStacks(left - 1, rows, evaluate);
	rows.pop_back();
}

void FindRows(const std::vector<double> &ratios, const auto &evaluate) {
	const auto count = int(ratios.size());
	auto prefix = std::vector<double>(count + 1);
	for (auto i = 0; i != count; ++i) {
		prefix[i + 1] = prefix[i] + 1. / ratios[i];
	}
	auto cost = std::vector(count + 1, std::numeric_limits<double>::infinity());
	auto next = cost;
	auto cuts = std::vector(count + 1, std::vector<int>(count + 1));
	cost[0] = 0.;
	for (auto rows = 1; rows <= count; ++rows) {
		for (auto end = rows; end <= count; ++end) {
			next[end] = std::numeric_limits<double>::infinity();
			for (auto begin = rows - 1; begin < end; ++begin) {
				const auto largest = std::max(cost[begin], prefix[end] - prefix[begin]);
				if (largest < next[end]) {
					next[end] = largest;
					cuts[rows][end] = begin;
				}
			}
		}
		cost.swap(next);
		auto partition = Rows(rows);
		auto end = count;
		for (auto row = rows; row > 0; --row) {
			const auto begin = cuts[row][end];
			partition[row - 1].resize(end - begin, 1);
			end = begin;
		}
		evaluate(partition);
	}
}

std::vector<std::vector<int>> Orders(const std::vector<Tile> &tiles) {
	auto original = std::vector<int>(tiles.size());
	std::iota(original.begin(), original.end(), 0);
	auto grouped = original;
	const auto tall = [&](int i) {
		return tiles[i].size.width() < tiles[i].size.height();
	};
	const auto category = [&](int i) {
		return tiles[i].screen ? 0 : tall(i) ? 2 : 1;
	};
	std::stable_sort(grouped.begin(), grouped.end(), [&](int a, int b) {
		return category(a) < category(b);
	});
	auto wide = std::vector<int>();
	auto narrow = std::vector<int>();
	for (const auto i : original) {
		(tall(i) ? narrow : wide).push_back(i);
	}
	auto interleaved = std::vector<int>();
	for (auto a = size_t(0), b = size_t(0); a < wide.size() || b < narrow.size();) {
		for (auto i = 0; i != 2 && a < wide.size(); ++i) {
			interleaved.push_back(wide[a++]);
		}
		if (b < narrow.size()) {
			interleaved.push_back(narrow[b++]);
		}
	}
	auto result = std::vector<std::vector<int>>();
	result.push_back(std::move(original));
	for (auto *order : { &grouped, &interleaved }) {
		if (std::find(result.begin(), result.end(), *order) == result.end()) {
			result.push_back(std::move(*order));
		}
	}
	return result;
}

Layout ToPixels(
		const std::vector<Tile> &tiles,
		Geometry geometry,
		const Rows &rows,
		const std::vector<int> &order,
		const std::vector<double> &ratios,
		bool columns) {
	auto nativeScale = 0.;
	for (auto i = size_t(0); i != tiles.size(); ++i) {
		nativeScale = std::max(
			nativeScale, tiles[i].size.width() / geometry.tiles[i].width());
	}
	const auto extent = std::max(geometry.size.width(), geometry.size.height());
	auto scale = std::min(nativeScale, kMaxEdge / (extent + 2. * kGap));
	auto result = Layout();
	const auto pixels = [&](double position) {
		return int(std::lround(position * scale));
	};
	for (;;) {
		result.gap = int(std::lround(kGap * scale));
		if (!Place(rows, order, ratios, columns, result.gap / scale, geometry)) {
			scale -= 1. / extent;
			continue;
		}
		result.size = QSize(
			pixels(geometry.size.width()) + 2 * result.gap,
			pixels(geometry.size.height()) + 2 * result.gap);
		if (result.size.width() <= kMaxEdge && result.size.height() <= kMaxEdge) {
			break;
		}
		scale -= 1. / extent;
	}
	result.tiles.reserve(tiles.size());
	for (const auto &tile : geometry.tiles) {
		const auto left = pixels(tile.left());
		const auto top = pixels(tile.top());
		result.tiles.emplace_back(
			left + result.gap,
			top + result.gap,
			pixels(tile.right()) - left,
			pixels(tile.bottom()) - top);
	}
	return result;
}

} // namespace

Layout Arrange(const std::vector<Tile> &tiles) {
	if (tiles.empty()) {
		return {};
	} else if (tiles.size() == 1) {
		auto size = tiles.front().size;
		if (std::max(size.width(), size.height()) > kMaxEdge) {
			size.scale(kMaxEdge, kMaxEdge, Qt::KeepAspectRatio);
		}
		return { size, { QRect(QPoint(), size) } };
	}
	auto best = Geometry();
	auto candidate = Geometry();
	candidate.tiles.resize(tiles.size());
	auto bestScore = std::numeric_limits<double>::infinity();
	auto bestRows = Rows();
	auto bestOrder = std::vector<int>();
	auto bestRatios = std::vector<double>();
	auto bestColumns = false;
	const auto orders = Orders(tiles);
	for (const auto &order : orders) {
		for (const auto columns : { false, true }) {
			auto ratios = std::vector<double>();
			ratios.reserve(tiles.size());
			for (const auto i : order) {
				const auto size = tiles[i].size;
				const auto aspect = double(size.width()) / size.height();
				ratios.push_back(columns ? aspect : 1. / aspect);
			}
			const auto evaluate = [&](const Rows &rows) {
				if (!Place(rows, order, ratios, columns, kGap, candidate)) {
					return;
				}
				const auto score = Score(candidate, &order != &orders.front(), columns);
				if (score < bestScore - 1e-9) {
					best = candidate;
					bestScore = score;
					bestRows = rows;
					bestOrder = order;
					bestRatios = ratios;
					bestColumns = columns;
				}
			};
			if (tiles.size() <= kMaxExhaustiveTiles) {
				auto rows = Rows{ { 1 } };
				FindStacks(int(tiles.size()) - 1, rows, evaluate);
			} else {
				FindRows(ratios, evaluate);
			}
		}
	}
	return ToPixels(
		tiles, std::move(best), bestRows, bestOrder, bestRatios, bestColumns);
}

} // namespace Purple::CallSnapshot
