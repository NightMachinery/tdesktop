/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <crl/crl_object_on_queue.h>
#include "ui/emoji_config.h"

namespace Stickers {

class EmojiImageLoader {
public:
	using UniversalImages = Ui::Emoji::UniversalImages;

	explicit EmojiImageLoader(crl::weak_on_queue<EmojiImageLoader> weak);

	void init(std::shared_ptr<UniversalImages> images);

	[[nodiscard]] QImage prepare(EmojiPtr emoji) const;
	[[nodiscard]] QImage prepareWithoutOutline(EmojiPtr emoji) const;
	void switchTo(std::shared_ptr<UniversalImages> images);
	std::shared_ptr<UniversalImages> releaseImages();

private:
	[[nodiscard]] bool load(EmojiPtr emoji) const;
	void scheduleRelease(crl::time delay) const;
	void releaseUnused();

	crl::weak_on_queue<EmojiImageLoader> _weak;
	std::shared_ptr<UniversalImages> _images;
	mutable crl::time _lastUsed = 0;
	mutable bool _releaseScheduled = false;

};

} // namespace Stickers
