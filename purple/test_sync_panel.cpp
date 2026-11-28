#include "purple/purple_sync_panel_state.h"

#include <cassert>
#include <iostream>

int main() {
	using namespace Purple::SyncPanel;
	using namespace Qt::StringLiterals;
	const auto alt = Qt::AltModifier;
	const auto shift = Qt::ShiftModifier;
	const auto ctrl = Purple::ListFilter::kControl;
	const auto bare = Qt::NoModifier;
	const auto normal = KeyContext{ .modal = true };
	const auto list = KeyContext{ .modal = true, .hasFilter = true, .hasQuery = true };
	auto edit = list;
	edit.editing = true;
	auto preedit = edit;
	preedit.preedit = true;
	auto count = 0;
	const auto check = [&](KeyContext context, int key, Qt::KeyboardModifiers mods,
			KeyAction action, const QString &text = QString(), int physical = 0) {
		const auto event = QKeyEvent(QEvent::KeyPress, key, mods, text);
		assert(ResolveKey(event, physical ? physical : key, context) == action);
		++count;
	};

	check(normal, Qt::Key_J, bare, KeyAction::Next);
	check(normal, Qt::Key_K, bare, KeyAction::Previous);
	check(normal, Qt::Key_unknown, bare, KeyAction::Next, u"ت"_s, Qt::Key_J);
	check(normal, Qt::Key_Down, bare, KeyAction::Next);
	check(normal, Qt::Key_Up, bare, KeyAction::Previous);
	check(normal, Qt::Key_Down, alt, KeyAction::Unhandled);
	check(normal, Qt::Key_Q, bare, KeyAction::Back);
	check({}, Qt::Key_Q, bare, KeyAction::Unhandled);
	check({}, Qt::Key_J, bare, KeyAction::Unhandled);
	check({}, Qt::Key_Down, bare, KeyAction::Next);
	check({}, Qt::Key_Up, bare, KeyAction::Previous);
	check({}, Qt::Key_Escape, bare, KeyAction::Back);
	check({}, Qt::Key_Return, bare, KeyAction::Activate);
	check(list, Qt::Key_Slash, bare, KeyAction::FocusFilter);
	check(list, Qt::Key_7, shift, KeyAction::FocusFilter, u"/"_s);
	check(list, Qt::Key_A, bare, KeyAction::FocusFilter);
	check(list, Qt::Key_Escape, bare, KeyAction::ClearFilter);
	check(list, Qt::Key_Q, bare, KeyAction::Back);
	check(edit, Qt::Key_Return, bare, KeyAction::Activate);
	check(edit, Qt::Key_Enter, Qt::KeypadModifier, KeyAction::Activate);
	check(edit, Qt::Key_J, bare, KeyAction::Unhandled);
	check(edit, Qt::Key_Q, bare, KeyAction::Unhandled);
	check(edit, Qt::Key_G, ctrl, KeyAction::FocusList);
	check(edit, Qt::Key_P, ctrl, KeyAction::Previous);
	check(edit, Qt::Key_N, ctrl, KeyAction::Next);
	check(edit, Qt::Key_BracketLeft, ctrl, KeyAction::FocusList);
	check(preedit, Qt::Key_Enter, Qt::KeypadModifier, KeyAction::Consume);
	check(preedit, Qt::Key_Escape, bare, KeyAction::Consume);
	check(preedit, Qt::Key_N, ctrl, KeyAction::Unhandled);
	check(preedit, Qt::Key_J, bare, KeyAction::Unhandled);
	check(normal, Qt::Key_Space, bare, KeyAction::Activate);
	check(edit, Qt::Key_Space, bare, KeyAction::Unhandled);
	const auto shortcut = [](KeyContext context, int key, Qt::KeyboardModifiers mods,
			const QString &text = QString()) {
		return RowShortcut(QKeyEvent(QEvent::KeyPress, key, mods, text), key, context);
	};
	assert(shortcut(normal, Qt::Key_C, bare) == u'c');
	assert(shortcut(normal, Qt::Key_A, bare) == u'a');
	assert(shortcut(normal, Qt::Key_R, bare) == u'r');
	assert(shortcut(normal, Qt::Key_Slash, shift, u"?"_s) == u'?');
	assert(shortcut(normal, Qt::Key_C, ctrl).isNull());
	assert(shortcut(edit, Qt::Key_C, bare).isNull());
	assert(shortcut(preedit, Qt::Key_C, bare).isNull());
	assert(shortcut({}, Qt::Key_C, bare).isNull());
	assert(shortcut(list, Qt::Key_A, bare).isNull());
	assert(IsMotion(KeyAction::Next));
	assert(IsMotion(KeyAction::Previous));
	assert(!IsMotion(KeyAction::Activate));
	assert(!IsMotion(KeyAction::Back));
	assert(ActivityText(Activity::ChooseAccount) == u"Choose an account"_s);
	assert(ActivityText(Activity::Ready) == u"Ready to check"_s);
	assert(ActivityText(Activity::Checking) == u"Checking settings"_s);
	assert(ActivityText(Activity::Publishing) == u"Publishing settings"_s);
	assert(ActivityText(Activity::Waiting) == u"Waiting for Telegram"_s);
	assert(ActivityText(Activity::Review) == u"Review needed"_s);
	assert(ActivityText(Activity::Paused) == u"Sync paused"_s);
	std::cout << count + 20 << " Sync panel key and activity checks, 0 failures\n";
}
