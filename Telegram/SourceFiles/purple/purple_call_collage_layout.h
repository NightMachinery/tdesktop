#pragma once

#include <QtCore/QRect>
#include <QtCore/QSize>

#include <vector>

namespace Purple::CallSnapshot {

struct Tile {
	QSize size;
	bool screen = false;
};

struct Layout {
	QSize size;
	std::vector<QRect> tiles;
	int gap = 0;
};

[[nodiscard]] Layout Arrange(const std::vector<Tile> &tiles);

} // namespace Purple::CallSnapshot
