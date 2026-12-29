/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "chat_helpers/stickers_emoji_image_loader.h"

#include "base/call_delayed.h"
#include "styles/style_chat.h"

#include <QtCore/QtMath>

namespace Stickers {
namespace {

// A decoded sheet takes about 10 MB, all of them about 80 MB.
constexpr auto kReleaseUnusedDelay = 30 * crl::time(1000);

} // namespace

EmojiImageLoader::EmojiImageLoader(crl::weak_on_queue<EmojiImageLoader> weak)
: _weak(std::move(weak)) {
}

void EmojiImageLoader::init(std::shared_ptr<UniversalImages> images) {
	Expects(images != nullptr);

	_images = std::move(images);
}

bool EmojiImageLoader::load(EmojiPtr emoji) const {
	_lastUsed = crl::now();
	if (!_releaseScheduled) {
		_releaseScheduled = true;
		scheduleRelease(kReleaseUnusedDelay);
	}
	return _images->ensureLoaded(emoji);
}

void EmojiImageLoader::scheduleRelease(crl::time delay) const {
	crl::on_main([=, weak = _weak] {
		base::call_delayed(delay, [=] {
			weak.with([](EmojiImageLoader &loader) {
				loader.releaseUnused();
			});
		});
	});
}

void EmojiImageLoader::releaseUnused() {
	const auto left = _lastUsed + kReleaseUnusedDelay - crl::now();
	if (left > 0) {
		scheduleRelease(left);
		return;
	}
	_releaseScheduled = false;
	_images->clear();
}

QImage EmojiImageLoader::prepare(EmojiPtr emoji) const {
	const auto loaded = load(emoji);
	const auto factor = style::DevicePixelRatio();
	const auto side = st::largeEmojiSize + 2 * st::largeEmojiOutline;
	auto tinted = QImage(
		QSize(st::largeEmojiSize, st::largeEmojiSize) * factor,
		QImage::Format_ARGB32_Premultiplied);
	tinted.fill(Qt::white);
	if (loaded) {
		QPainter p(&tinted);
		p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
		_images->draw(
			p,
			emoji,
			st::largeEmojiSize * factor,
			0,
			0);
	}
	auto result = QImage(
		QSize(side, side) * factor,
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	if (loaded) {
		QPainter p(&result);
		const auto delta = st::largeEmojiOutline * factor;
		const auto planar = std::array<QPoint, 4>{ {
			{ 0, -1 },
			{ -1, 0 },
			{ 1, 0 },
			{ 0, 1 },
		} };
		for (const auto &shift : planar) {
			for (auto i = 0; i != delta; ++i) {
				p.drawImage(QPoint(delta, delta) + shift * (i + 1), tinted);
			}
		}
		const auto diagonal = std::array<QPoint, 4>{ {
			{ -1, -1 },
			{ 1, -1 },
			{ -1, 1 },
			{ 1, 1 },
		} };
		const auto corrected = int(base::SafeRound(delta / M_SQRT2));
		for (const auto &shift : diagonal) {
			for (auto i = 0; i != corrected; ++i) {
				p.drawImage(QPoint(delta, delta) + shift * (i + 1), tinted);
			}
		}
		_images->draw(
			p,
			emoji,
			st::largeEmojiSize * factor,
			delta,
			delta);
	}
	return result;
}

QImage EmojiImageLoader::prepareWithoutOutline(EmojiPtr emoji) const {
	if (!load(emoji)) {
		return QImage();
	}
	const auto factor = style::DevicePixelRatio();
	auto result = QImage(
		QSize(st::largeEmojiSize, st::largeEmojiSize) * factor,
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	{
		QPainter p(&result);
		_images->draw(p, emoji, st::largeEmojiSize * factor, 0, 0);
	}
	return result;
}

void EmojiImageLoader::switchTo(std::shared_ptr<UniversalImages> images) {
	_images = std::move(images);
}

auto EmojiImageLoader::releaseImages() -> std::shared_ptr<UniversalImages> {
	return std::exchange(
		_images,
		std::make_shared<UniversalImages>(_images->id()));
}

} // namespace Stickers
