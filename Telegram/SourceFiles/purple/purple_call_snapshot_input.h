#pragma once

#include <QtCore/QSize>

#include <cstdint>
#include <span>

namespace Purple::CallSnapshot {

[[nodiscard]] constexpr bool TakesCallKey(
		bool activeWindow,
		bool activePanel,
		bool acceptsText,
		bool popup,
		bool preedit,
		bool autoRepeat) {
	return activeWindow && activePanel && !acceptsText
		&& !popup && !preedit && !autoRepeat;
}

enum class FrameRead {
	None,
	Argb,
	Yuv,
};

[[nodiscard]] constexpr FrameRead FrameReadFor(bool hasImage, bool hasSize) {
	return hasImage ? FrameRead::Argb : hasSize ? FrameRead::Yuv : FrameRead::None;
}

enum class BoostQuality {
	None,
	Medium,
	Full,
};

[[nodiscard]] constexpr BoostQuality ChooseBoost(
		int remoteSources,
		int cameras,
		int reserved,
		int selectedScreenCost) {
	constexpr auto kBudget = 16;
	constexpr auto kFullCost = 4;
	if (remoteSources > 0 && remoteSources <= 4
		&& remoteSources * kFullCost + reserved <= kBudget) {
		return BoostQuality::Full;
	}
	return (remoteSources <= 16 && cameras > 0
		&& cameras + reserved + selectedScreenCost <= kBudget)
		? BoostQuality::Medium
		: BoostQuality::None;
}

[[nodiscard]] inline bool QualityImproved(
		std::span<const QSize> before,
		std::span<const QSize> after) {
	const auto pixels = [](QSize size) {
		return size.isEmpty() ? int64_t(0) : int64_t(size.width()) * size.height();
	};
	for (auto i = size_t(0); i != before.size(); ++i) {
		if (pixels(after[i]) > pixels(before[i])) {
			return true;
		}
	}
	return false;
}

} // namespace Purple::CallSnapshot
