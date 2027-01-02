/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_cloud_file.h"
#include "purple/purple_low_data_flag.h"

namespace Purple {

// In the low data mode avatars, thumbnails and the like come only from the
// local cache.
[[nodiscard]] inline LoadFromCloudSetting LoadPreviewSetting() {
	return LowDataOr(LoadFromLocalOnly, LoadFromCloudOrLocal);
}

// They are looked up there once, not at every paint.
[[nodiscard]] inline bool SkipLocalRetry(const Data::CloudFile &file) {
	return LowDataMode()
		&& (file.flags & Data::CloudFile::Flag::Cancelled);
}

} // namespace Purple
