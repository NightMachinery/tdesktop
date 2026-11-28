#pragma once

#include "purple/purple_list_filter_keys.h"

namespace Purple::SyncPanel {

enum class KeyAction {
	Unhandled,
	Consume,
	Next,
	Previous,
	Activate,
	FocusFilter,
	FocusList,
	ClearFilter,
	Back,
};

struct KeyContext {
	bool modal = false;
	bool hasFilter = false;
	bool editing = false;
	bool hasQuery = false;
	bool preedit = false;
};

[[nodiscard]] inline KeyAction ResolveKey(
		const QKeyEvent &event,
		int physical,
		KeyContext context) {
	const auto mods = event.modifiers() & ~Qt::KeypadModifier;
	if (context.preedit) {
		return ListFilter::ProtectPreedit(physical, mods, context.modal)
			? KeyAction::Consume
			: KeyAction::Unhandled;
	}
	const auto exit = (!mods && physical == Qt::Key_Escape)
		|| (context.modal && ListFilter::Exit(physical, mods));
	if (exit) {
		return context.editing ? KeyAction::FocusList
			: context.hasQuery ? KeyAction::ClearFilter
			: KeyAction::Back;
	}
	if (!mods && (ListFilter::Submit(physical)
		|| (!context.editing && physical == Qt::Key_Space))) {
		return KeyAction::Activate;
	}
	const auto plain = !mods && context.modal && !context.editing;
	const auto control = context.modal && mods == ListFilter::kControl;
	if ((!mods && physical == Qt::Key_Down)
		|| (plain && physical == Qt::Key_J)
		|| (control && physical == Qt::Key_N)) {
		return KeyAction::Next;
	}
	if ((!mods && physical == Qt::Key_Up)
		|| (plain && physical == Qt::Key_K)
		|| (control && physical == Qt::Key_P)) {
		return KeyAction::Previous;
	}
	if (plain && physical == Qt::Key_Q) {
		return KeyAction::Back;
	}
	if (context.modal && context.hasFilter && !context.editing
		&& ListFilter::Enter(event, physical)) {
		return KeyAction::FocusFilter;
	}
	return KeyAction::Unhandled;
}

[[nodiscard]] inline QChar RowShortcut(
		const QKeyEvent &event,
		int physical,
		KeyContext context) {
	if (!context.modal || context.hasFilter || context.editing || context.preedit) {
		return {};
	}
	const auto mods = event.modifiers() & ~Qt::KeypadModifier;
	if ((!mods || mods == Qt::ShiftModifier) && event.text() == u"?") {
		return u'?';
	}
	return (!mods && physical >= Qt::Key_A && physical <= Qt::Key_Z)
		? QChar(u'a' + (physical - Qt::Key_A))
		: QChar();
}

[[nodiscard]] inline bool IsMotion(KeyAction action) {
	return action == KeyAction::Next || action == KeyAction::Previous;
}

enum class Activity {
	ChooseAccount,
	Ready,
	Checking,
	Publishing,
	Waiting,
	Review,
	Paused,
	Connected,
	ReadyToPublish,
	Resolving,
};

[[nodiscard]] inline QString ActivityText(Activity activity) {
	using namespace Qt::StringLiterals;
	switch (activity) {
	case Activity::ChooseAccount: return u"Choose an account"_s;
	case Activity::Ready: return u"Ready to check"_s;
	case Activity::Checking: return u"Checking settings"_s;
	case Activity::Publishing: return u"Publishing settings"_s;
	case Activity::Waiting: return u"Waiting for Telegram"_s;
	case Activity::Review: return u"Review needed"_s;
	case Activity::Paused: return u"Sync paused"_s;
	case Activity::Connected: return u"Connected"_s;
	case Activity::ReadyToPublish: return u"Ready to publish"_s;
	case Activity::Resolving: return u"Finding the sync chat"_s;
	}
	return {};
}

} // namespace Purple::SyncPanel
