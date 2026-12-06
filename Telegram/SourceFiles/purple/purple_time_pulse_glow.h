#pragma once

#include "purple/purple_settings.h"

#include <QtGui/QPainter>

#include <algorithm>

namespace Purple::TimePulse {

inline void PaintGlow(
		QPainter &p,
		QSize size,
		QColor color,
		double normalDepth,
		double opacity,
		const TimePulseAppearance &appearance) {
	const auto w = size.width();
	const auto h = size.height();
	const auto depth = std::min({ w / 2., h / 2., normalDepth * appearance.depthScale });
	if (appearance.tintFraction > 0.) {
		color.setAlphaF(opacity * appearance.tintFraction);
		p.fillRect(QRect(QPoint(), size), color);
	}
	const auto edge = [&](QRectF rect, QPointF from, QPointF to) {
		auto gradient = QLinearGradient(from, to);
		color.setAlphaF(opacity);
		gradient.setColorAt(0., color);
		color.setAlphaF(opacity * .48);
		gradient.setColorAt(.24, color);
		color.setAlphaF(opacity * .10);
		gradient.setColorAt(.58, color);
		color.setAlphaF(0.);
		gradient.setColorAt(1., color);
		p.fillRect(rect, gradient);
	};
	edge({ 0, 0, depth, double(h) }, { 0, 0 }, { depth, 0 });
	edge({ w - depth, 0, depth, double(h) }, { double(w), 0 }, { w - depth, 0 });
	edge({ 0, 0, double(w), depth }, { 0, 0 }, { 0, depth });
	edge({ 0, h - depth, double(w), depth }, { 0, double(h) }, { 0, h - depth });
	if (appearance.rimFraction > 0.) {
		const auto rim = depth * appearance.rimFraction;
		const auto inset = rim / 2.;
		color.setAlphaF(opacity * .65);
		p.save();
		p.setPen(QPen(color, rim));
		p.setBrush(Qt::NoBrush);
		p.drawRect(QRectF(inset, inset, w - rim, h - rim));
		p.restore();
	}
}

} // namespace Purple::TimePulse
