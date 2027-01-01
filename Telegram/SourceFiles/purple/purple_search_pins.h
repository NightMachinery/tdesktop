/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "rpl/flatten_latest.h"
#include "rpl/map.h"
#include "rpl/producer.h"
#include "ui/widgets/menu/menu_add_action_callback.h"

#include <vector>

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Window {
class SessionController;
} // namespace Window

namespace Purple {

// People pinned at the head of the search panel's frequent contacts. They are
// [suggestions] pinned in the account's own settings.toml.
[[nodiscard]] bool PinnedInSearch(not_null<PeerData*> peer);

// The row's people: pins first, then the frequent contacts. Empty pins when
// frequent contacts are off and the pins are not meant to outlive them.
[[nodiscard]] std::vector<not_null<PeerData*>> SearchRowPeers(
	not_null<Main::Session*> session);

// Whether the row still has somebody once frequent contacts are off.
[[nodiscard]] bool SearchPinsOutliveFrequent(
	not_null<Main::Session*> session);

// Fires when the pins, their visibility or the frequent contacts switch change.
[[nodiscard]] rpl::producer<> SearchRowChanges(
	not_null<Main::Session*> session);

template <typename Factory>
[[nodiscard]] auto RestartOnSearchRowChange(
		not_null<Main::Session*> session,
		Factory factory) {
	return rpl::single(factory())
		| rpl::then(SearchRowChanges(session) | rpl::map([=] {
			return factory();
		}))
		| rpl::flatten_latest();
}

void AddSearchPinAction(
	const Ui::Menu::MenuCallback &add,
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);

void AddSearchPinSettings(::Settings::Builder::SectionBuilder &builder);

} // namespace Purple
