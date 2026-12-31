/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/style/style_core.h"

#include <QtGui/QImage>
#include <QtGui/QPainter>

namespace Purple {

// Keeps what a paint function drew and draws it again as one picture, until
// the size, the screen scale, the palette or the variant changes. Only for
// painting that depends on nothing else. It must start at the origin.
class PaintedOnce final {
public:
	template <typename Paint>
	int paint(QPainter &p, QSize size, int variant, Paint &&paint) {
		const auto ratio = p.device()->devicePixelRatio();
		const auto palette = style::PaletteVersion();
		if (size.isEmpty()) {
			return paint(p);
		} else if (_image.isNull()
			|| _size != size
			|| _ratio != ratio
			|| _palette != palette
			|| _variant != variant) {
			_size = size;
			_ratio = ratio;
			_palette = palette;
			_variant = variant;
			_image = QImage(
				(QSizeF(size) * ratio).toSize(),
				QImage::Format_ARGB32_Premultiplied);
			_image.setDevicePixelRatio(ratio);
			_image.fill(Qt::transparent);
			auto q = QPainter(&_image);
			_result = paint(q);
		}
		p.drawImage(QPoint(), _image);
		return _result;
	}

private:
	QImage _image;
	QSize _size;
	double _ratio = 0.;
	int _palette = 0;
	int _variant = 0;
	int _result = 0;

};

} // namespace Purple
