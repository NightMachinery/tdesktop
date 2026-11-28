#pragma once

#include "base/system_unlock.h"

namespace Purple {

enum class SystemUnlockLight {
	Off,
	Armed,
	Success,
	Failure,
};

#ifdef Q_OS_MAC
void SuggestSystemUnlock(
	not_null<QWidget*> lock,
	not_null<QWidget*> anchor,
	const QString &text,
	Fn<void(base::SystemUnlockResult)> done,
	Fn<void(SystemUnlockLight)> light);
void CancelSystemUnlock(not_null<QWidget*> lock);
#else
inline void SuggestSystemUnlock(
	not_null<QWidget*> lock,
	not_null<QWidget*>,
	const QString &text,
	Fn<void(base::SystemUnlockResult)> done,
	Fn<void(SystemUnlockLight)>) {
	base::SuggestSystemUnlock(lock, text, std::move(done));
}
inline void CancelSystemUnlock(not_null<QWidget*>) {
}
#endif

} // namespace Purple
