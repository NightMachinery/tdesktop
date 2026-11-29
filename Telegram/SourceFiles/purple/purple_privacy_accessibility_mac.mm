#include "purple/purple_privacy_canvas.h"

#include <AppKit/AppKit.h>

namespace Purple::PrivacyVisual {

bool PrefersReducedMotion() {
	return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}

bool PrefersFlatColors() {
	return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldIncreaseContrast]
		|| PrefersReducedMotion();
}

} // namespace Purple::PrivacyVisual
