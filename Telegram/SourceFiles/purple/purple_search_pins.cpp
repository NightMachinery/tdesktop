/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_search_pins.h"

#include "base/weak_ptr.h"
#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "data/components/top_peers.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "purple/purple_config.h"
#include "purple/purple_gate.h"
#include "purple/purple_search_pins_rules.h"
#include "purple/purple_suggestions.h"
#include "settings/settings_builder.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Purple {
namespace {

using Ids = std::vector<PeerIdValue>;

[[nodiscard]] const Suggestions &Current(not_null<Main::Session*> session) {
	return AccountSettings(session).suggestions;
}

[[nodiscard]] UserData *PinnedUser(
		not_null<Main::Session*> session,
		PeerIdValue id) {
	const auto user = (id > 0)
		? session->data().userLoaded(UserId(BareId(id)))
		: nullptr;
	return (user && !user->isInaccessible()) ? user : nullptr;
}

[[nodiscard]] std::vector<not_null<PeerData*>> PinnedPeers(
		not_null<Main::Session*> session) {
	auto result = std::vector<not_null<PeerData*>>();
	for (const auto id : Current(session).pinned) {
		if (const auto user = PinnedUser(session, id)) {
			result.push_back(user);
		}
	}
	return result;
}

[[nodiscard]] bool PinsShown(not_null<Main::Session*> session) {
	return !session->topPeers().disabled() || Current(session).pinnedWhenOff;
}

// Every edit here ends in the account's own file, and a refusal says why.
void Write(
		not_null<Window::SessionController*> controller,
		Fn<SpliceResult(const QString &text, const QString &path)> edit) {
	const auto session = &controller->session();
	const auto result = WriteOwnAccountSettings(session, std::move(edit));
	if (!result.ok) {
		ShowAccountSettingsRefusal(
			controller->uiShow(),
			result.error,
			session,
			&controller->window());
	}
}

void WritePins(not_null<Window::SessionController*> controller, Ids ids) {
	const auto title = TitleResolver(&controller->session());
	Write(controller, [=](const QString &text, const QString &path) {
		return SetSuggestionPinned(text, path, ids, title);
	});
}

class PinnedPeopleController final : public ChatsListBoxController {
public:
	explicit PinnedPeopleController(not_null<Main::Session*> session)
	: ChatsListBoxController(session)
	, _session(session) {
	}

	Main::Session &session() const override {
		return *_session;
	}

	QString savedMessagesChatStatus() const override {
		return tr::lng_saved_forward_here(tr::now);
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		delegate()->peerListSetRowChecked(row, !row->checked());
	}

private:
	void prepareViewHook() override {
		delegate()->peerListSetTitle(tr::lng_purple_search_pins());
		delegate()->peerListAddSelectedPeers(PinnedPeers(_session));
	}

	std::unique_ptr<Row> createRow(not_null<History*> history) override {
		const auto user = history->peer->asUser();
		return (user && !user->isInaccessible())
			? std::make_unique<Row>(history)
			: nullptr;
	}

	const not_null<Main::Session*> _session;

};

void EditPins(not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	auto offered = Ids();
	for (const auto &peer : PinnedPeers(session)) {
		offered.push_back(IdOf(peer));
	}
	const auto weak = base::make_weak(controller);
	auto init = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_settings_save(), [=] {
			auto checked = Ids();
			for (const auto &peer : box->collectSelectedRows()) {
				checked.push_back(IdOf(peer));
			}
			const auto strong = weak.get();
			box->closeBox();
			if (strong) {
				const auto &now = Current(&strong->session()).pinned;
				WritePins(strong, PickedSearchPins(now, offered, checked));
			}
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	};
	controller->show(
		Box<PeerListBox>(
			std::make_unique<PinnedPeopleController>(session),
			std::move(init)),
		Ui::LayerOption::KeepOther);
}

} // namespace

bool PinnedInSearch(not_null<PeerData*> peer) {
	return peer->isUser()
		&& ranges::contains(
			Current(&peer->session()).pinned,
			IdOf(peer));
}

std::vector<not_null<PeerData*>> SearchRowPeers(
		not_null<Main::Session*> session) {
	auto frequent = session->topPeers().list();
	return PinsShown(session)
		? SearchPinsFirst(
			WithoutHiddenSuggestions(PinnedPeers(session)),
			frequent)
		: frequent;
}

bool SearchPinsOutliveFrequent(not_null<Main::Session*> session) {
	return Current(session).pinnedWhenOff && !PinnedPeers(session).empty();
}

rpl::producer<> SearchRowChanges(not_null<Main::Session*> session) {
	struct State {
		std::vector<not_null<PeerData*>> pins;
		bool shown = false;
		bool disabled = false;

		bool operator==(const State &) const = default;
	};
	return rpl::merge(
		SettingsChanges(),
		session->topPeers().updates(),
		session->data().chatsListLoadedEvents() | rpl::to_empty
	) | rpl::map([=] {
		return State{
			.pins = PinnedPeers(session),
			.shown = PinsShown(session),
			.disabled = session->topPeers().disabled(),
		};
	}) | rpl::distinct_until_changed() | rpl::to_empty;
}

void AddSearchPinAction(
		const Ui::Menu::MenuCallback &add,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	const auto session = &peer->session();
	if (!peer->isUser()
		|| session != &controller->session()
		|| !PinsShown(session)) {
		return;
	}
	const auto pinned = PinnedInSearch(peer);
	const auto weak = base::make_weak(controller);
	add(
		(pinned ? tr::lng_purple_search_unpin : tr::lng_purple_search_pin)(
			tr::now),
		[=] {
			if (const auto strong = weak.get()) {
				WritePins(strong, WithSearchPin(
					Current(&strong->session()).pinned,
					IdOf(peer),
					!pinned));
			}
		},
		pinned ? &st::menuIconUnpin : &st::menuIconPin);
}

void AddSearchPinSettings(::Settings::Builder::SectionBuilder &builder) {
	const auto session = builder.session();
	const auto weak = base::make_weak(builder.controller());
	const auto changes = [=] {
		return rpl::single(rpl::empty) | rpl::then(SettingsChanges());
	};
	builder.addButton({
		.id = u"privacy/purple_search_pins"_q,
		.title = tr::lng_purple_search_pins(),
		.st = &st::settingsButtonNoIcon,
		.label = changes() | rpl::map([=] {
			const auto count = int(Current(session).pinned.size());
			return count
				? QString::number(count)
				: tr::lng_purple_search_pins_none(tr::now);
		}),
		.onClick = [=] {
			if (const auto strong = weak.get()) {
				EditPins(strong);
			}
		},
		.keywords = { u"purple"_q, u"pin"_q, u"frequent"_q, u"search"_q },
	});
	const auto refresh = std::make_shared<rpl::event_stream<>>();
	const auto toggle = builder.addButton({
		.id = u"privacy/purple_search_pins_when_off"_q,
		.title = tr::lng_purple_search_pins_when_off(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::merge(
			changes(),
			refresh->events()
		) | rpl::map([=] {
			return Current(session).pinnedWhenOff;
		}),
		.keywords = { u"purple"_q, u"pin"_q, u"frequent"_q, u"search"_q },
	});
	if (toggle) {
		toggle->toggledChanges(
		) | rpl::filter([=](bool value) {
			return value != Current(session).pinnedWhenOff;
		}) | rpl::on_next([=](bool value) {
			if (const auto strong = weak.get()) {
				Write(strong, [=](const QString &text, const QString &path) {
					return SetTableBool(
						text,
						path,
						u"suggestions"_q,
						u"pinned_when_off_p"_q,
						value);
				});
			}
			if (value != Current(session).pinnedWhenOff) {
				refresh->fire({});
			}
		}, toggle->lifetime());
	}
}

} // namespace Purple
