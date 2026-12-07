#pragma once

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

} // namespace Purple::CallSnapshot
