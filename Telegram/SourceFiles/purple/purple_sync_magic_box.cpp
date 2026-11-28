#include "purple/purple_sync_magic_box.h"

#include "purple/purple_sync_panel.h"
#include "purple/purple_keys.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_folder.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "purple/purple_notices.h"
#include "purple/purple_privacy_screen.h"
#include "purple/purple_sync_magic_service.h"
#include "purple/purple_sync_magic_telegram.h"
#include "purple/purple_sync_setup_box.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/slide_wrap.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QLocale>

namespace Purple {
namespace {


SyncMagicFrame FrameOf(not_null<Main::Session*> session) {
	const auto chat = SyncMagicChatOf(session);
	return chat
		? SyncMagicFrameOf(chat->last(), chat->binding())
		: SyncMagicFrame();
}

std::optional<MagicChatCandidate> LocalOf(
		not_null<Main::Session*> session,
		PeerToken chat) {
	if (chat.kind != PeerTokenKind::Channel) {
		return std::nullopt;
	}
	const auto channel = session->data().channelLoaded(ChannelId(chat.id));
	if (!channel) {
		return std::nullopt;
	}
	auto result = SyncMagicLocalCandidate(channel);
	if (channel->membersCountKnown()) {
		result.facts.otherMembers = uint64_t(std::max(channel->membersCount() - 1, 0));
	}
	return result;
}

QString PickRefusal(SyncMagicPick pick) {
	switch (pick) {
	case SyncMagicPick::NotAlone: return tr::lng_purple_magic_pick_not_alone(tr::now);
	case SyncMagicPick::Unknown: return tr::lng_purple_magic_pick_unknown(tr::now);
	case SyncMagicPick::Unsupported: return tr::lng_purple_magic_pick_unsupported(tr::now);
	case SyncMagicPick::Allowed: break;
	}
	return QString();
}

void AddChoices(
		not_null<Dialogs::MainList*> list,
		std::vector<not_null<ChannelData*>> &result) {
	for (const auto &row : list->indexed()->all()) {
		const auto history = row->history();
		const auto channel = history ? history->peer->asMegagroup() : nullptr;
		if (channel && channel->amIn()) {
			result.push_back(channel);
		}
	}
}

void ChooseChatBox(
		not_null<SyncPage*> box,
		not_null<Main::Session*> session,
		Fn<bool()> current,
		Fn<void(PeerToken)> chosen) {
	box->setTitle(tr::lng_purple_magic_choose());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		tr::lng_purple_magic_choose_about(tr::now),
		st::boxDividerLabel));
	struct Choice {
		QString label;
		PeerToken chat;
		not_null<Ui::SlideWrap<Ui::SettingsButton>*> row;
	};
	const auto filter = box->add(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		rpl::single(ModalKeysEnabled())
			| rpl::then(ModalKeysEnabledChanges())
			| rpl::map([](bool modal) {
				return modal ? u"i or / to filter"_q : u"Filter sync chats…"_q;
			})), st::boxRowPadding);
	box->setFilter(filter);
	const auto status = box->add(object_ptr<Ui::FlatLabel>(
		box, QString(), st::boxDividerLabel), st::boxRowPadding);
	auto choices = std::vector<Choice>();
	const auto add = [&](QString name, PeerToken chat) {
		if (std::any_of(begin(choices), end(choices), [&](const Choice &choice) {
			return choice.chat == chat;
		})) {
			return;
		}
		const auto row = box->add(
			object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
				box,
				::Settings::CreateButtonWithIcon(
					box,
					rpl::single(name),
					st::settingsButtonNoIcon)));
		choices.push_back({ std::move(name), chat, row });
		box->markFilterChoice(row->entity());
		row->entity()->setClickedCallback([=] {
			if (!current()) {
				box->closeBox();
				return;
			}
			const auto refusal = PickRefusal(SyncMagicPickOf(chat, LocalOf(session, chat)));
			if (!refusal.isEmpty()) {
				status->setText(refusal);
				return;
			}
			const auto done = chosen;
			box->closeBox();
			done(chat);
		});
	};
	add(tr::lng_purple_chat_self(tr::now), PeerToken{});
	auto channels = std::vector<not_null<ChannelData*>>();
	auto &data = session->data();
	AddChoices(data.chatsList(nullptr), channels);
	if (const auto archive = data.folderLoaded(Data::Folder::kId)) {
		AddChoices(archive->chatsList(), channels);
	}
	for (const auto &channel : channels) {
		add(channel->name(), PeerToken{
			PeerTokenKind::Channel,
			peerToChannel(channel->id).bare });
	}
	filter->changes() | rpl::on_next([=] {
		const auto query = filter->getLastText().trimmed();
		auto any = false;
		for (const auto &choice : choices) {
			const auto visible = choice.label.contains(query, Qt::CaseInsensitive);
			choice.row->toggle(visible, anim::type::instant);
			any = any || visible;
		}
		status->setText(any ? QString() : u"No matching sync chats."_q);
		box->refreshFilterSelection();
	}, box->lifetime());
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

bool OpenChat(
		not_null<Main::Session*> session,
		PeerToken chat) {
	const auto window = Core::App().activeWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	const auto peer = (chat.kind == PeerTokenKind::Channel)
		? session->data().channelLoaded(ChannelId(chat.id))
		: nullptr;
	if (!controller || &controller->session() != session || !peer) {
		return false;
	}
	controller->showPeerHistory(peer);
	return true;
}

} // namespace

QString SyncMagicProblemText(SyncChatProblem problem) {
	switch (problem) {
	case SyncChatProblem::ChatGone: return tr::lng_purple_magic_problem_chat_gone(tr::now);
	case SyncChatProblem::ChatLeft: return tr::lng_purple_magic_problem_chat_left(tr::now);
	case SyncChatProblem::NotMegagroup: return tr::lng_purple_magic_problem_not_megagroup(tr::now);
	case SyncChatProblem::NotCreator: return tr::lng_purple_magic_problem_not_creator(tr::now);
	case SyncChatProblem::ExtraMember: return tr::lng_purple_magic_problem_extra_member(tr::now);
	case SyncChatProblem::ExtraAdmin: return tr::lng_purple_magic_problem_extra_admin(tr::now);
	case SyncChatProblem::PublicUsername: return tr::lng_purple_magic_problem_public_username(tr::now);
	case SyncChatProblem::Restricted: return tr::lng_purple_magic_problem_restricted(tr::now);
	case SyncChatProblem::CannotPost: return tr::lng_purple_magic_problem_cannot_post(tr::now);
	case SyncChatProblem::ForeignRecord: return tr::lng_purple_magic_problem_foreign_record(tr::now);
	case SyncChatProblem::ForwardedRecord: return tr::lng_purple_magic_problem_forwarded_record(tr::now);
	case SyncChatProblem::ViaBotRecord: return tr::lng_purple_magic_problem_via_bot_record(tr::now);
	case SyncChatProblem::CreateLimit: return tr::lng_purple_magic_problem_create_limit(tr::now);
	case SyncChatProblem::MagicIneligible: return tr::lng_purple_magic_problem_magic_ineligible(tr::now);
	case SyncChatProblem::SpaceMismatch: return tr::lng_purple_magic_problem_space_mismatch(tr::now);
	case SyncChatProblem::RequestRefused: return tr::lng_purple_magic_problem_request_refused(tr::now);
	case SyncChatProblem::None: break;
	}
	return QString();
}

QString SyncMagicChatCaption(
		not_null<Main::Session*> session,
		const SyncMagicFrame &frame) {
	if (!frame.chat) {
		return {};
	}
	if (frame.savedMessages()) {
		return tr::lng_purple_chat_self(tr::now);
	}
	if (frame.manual) {
		if (const auto local = LocalOf(session, *frame.chat)) {
			return local->title;
		}
	}
	return tr::lng_purple_magic_magic_chat(tr::now);
}

QString SyncMagicStatusText(
		not_null<Main::Session*> session,
		const SyncMagicFrame &frame) {
	switch (frame.line) {
	case SyncMagicFrame::Line::Using: {
		const auto name = SyncMagicChatCaption(session, frame);
		const auto line = tr::lng_purple_magic_using(tr::now, lt_chat, name);
		return frame.manual
			? (line + u' ' + tr::lng_purple_magic_picked(tr::now))
			: line;
	}
	case SyncMagicFrame::Line::Waiting: {
		const auto time = QLocale().toString(
			base::unixtime::parse(TimeId(frame.retryAt)),
			QLocale::ShortFormat);
		return frame.telegram
			? (frame.retryAt > 0
				? tr::lng_purple_magic_waiting(tr::now, lt_time, time)
				: tr::lng_purple_magic_waiting_later(tr::now))
			: (frame.retryAt > 0
				? tr::lng_purple_magic_retrying(tr::now, lt_time, time)
				: tr::lng_purple_magic_retrying_later(tr::now));
	}
	case SyncMagicFrame::Line::Problem:
		return tr::lng_purple_magic_paused(
			tr::now,
			lt_reason,
			SyncMagicProblemText(frame.problem));
	case SyncMagicFrame::Line::Looking:
		break;
	}
	return tr::lng_purple_magic_looking(tr::now);
}

void AcknowledgeSyncMagicProblem(
		not_null<Main::Session*> session,
		const SyncMagicFrame &frame) {
	if (const auto chat = frame.showProblem ? SyncMagicChatOf(session) : nullptr) {
		chat->shown();
	}
}

void ToastSyncMagicProblem(not_null<Main::Session*> session) {
	const auto chat = SyncMagicChatOf(session);
	const auto frame = FrameOf(session);
	const auto window = Core::App().activeWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	if (!chat || !frame.showProblem || !controller || &controller->session() != session) {
		return;
	}
	chat->shown();
	const auto statusText = SyncMagicStatusText(session, frame);
	const auto weakSession = base::make_weak(session.get());
	const auto openSettings = [=](not_null<Window::Controller*> host) {
		const auto own = host->sessionController();
		if (own && &own->session() == weakSession.get() && !host->locked()
			&& !PrivacyScreenActiveAny()) {
			const auto weakOwn = base::make_weak(own);
			own->show(Box(SyncMagicChatBox, &own->session(), [=] {
				return weakOwn.get() != nullptr;
			}));
		}
	};
	ShowPurpleNotice({
		.session = session,
		.window = &controller->window(),
		.scope = u"Sync chat"_q,
		.summary = statusText,
		.coalesceKey = u"sync_magic:problem:"_q + PurpleNoticeAccountKey(session),
		.severity = ModalNotices::NoticeSeverity::Warning,
		.background = true,
		.primaryAction = PurpleNoticeAction{
			.label = tr::lng_purple_magic_problem_open(tr::now),
			.run = openSettings,
		},
	});
}

void NoticeUnlinkedSyncSettings(not_null<Main::Session*> session) {
	static auto shown = false;
	const auto window = Core::App().activeWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	if (shown || !controller || &controller->session() != session
		|| !SyncMagicSettingsUnlinked(session)) {
		return;
	}
	shown = true;
	const auto weak = base::make_weak(session.get());
	ShowPurpleNotice({
		.session = session,
		.window = &controller->window(),
		.scope = u"Sync across devices"_q,
		.summary = u"Not linked to sync. Settings edits stay on this device."_q,
		.coalesceKey = u"sync:settings-unlinked"_q,
		.severity = ModalNotices::NoticeSeverity::Warning,
		.background = true,
		.primaryAction = PurpleNoticeAction{
			.label = u"Join"_q,
			.run = [=](not_null<Window::Controller*> host) {
				const auto own = host->sessionController();
				if (own && &own->session() == weak.get() && !host->locked()
					&& !PrivacyScreenActiveAny() && SyncMagicSettingsUnlinked(&own->session())) {
					own->show(Box(SyncSetupBoxForAccount, &own->session()));
				}
			},
		},
	});
}

void BuildSyncMagicPage(
		not_null<SyncPage*> box,
		not_null<Main::Session*> session,
		Fn<bool()> current) {
	box->setTitle(tr::lng_purple_chat_title());
	const auto weak = base::make_weak(session);
	const auto live = [=] {
		return weak.get() && current && current() && SyncMagicChatOf(session);
	};
	const auto container = box->verticalLayout();
	const auto status = box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		QString(),
		st::boxLabel));
	const auto check = ::Settings::AddButtonWithIcon(
		container,
		tr::lng_purple_magic_check(),
		st::settingsButtonNoIcon);
	const auto wrapped = [=](rpl::producer<QString> text) {
		return container->add(object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
			container,
			::Settings::CreateButtonWithIcon(
				container,
				std::move(text),
				st::settingsButtonNoIcon)));
	};
	const auto openRow = wrapped(tr::lng_purple_magic_open());
	const auto listedRow = container->add(object_ptr<Ui::SlideWrap<Ui::Checkbox>>(
		box,
		object_ptr<Ui::Checkbox>(box, tr::lng_purple_magic_listed(tr::now), false),
		st::boxRowPadding));
	const auto listed = listedRow->entity();
	const auto listedAbout = container->add(object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
		box,
		object_ptr<Ui::FlatLabel>(
			box,
			tr::lng_purple_magic_listed_about(tr::now),
			st::boxDividerLabel),
		st::boxRowPadding));
	const auto choose = ::Settings::AddButtonWithIcon(
		container,
		tr::lng_purple_magic_choose(),
		st::settingsButtonNoIcon);
	const auto useDefault = wrapped(tr::lng_purple_magic_use_default());
	const auto join = wrapped(tr::lng_purple_magic_join());

	const auto update = [=] {
		const auto available = live();
		const auto frame = available ? FrameOf(session) : SyncMagicFrame();
		box->setContext(available ? session->user()->name() : QString(),
			available ? SyncMagicChatCaption(session, frame) : QString());
		status->setText(available
			? SyncMagicStatusText(session, frame)
			: tr::lng_purple_chat_select_account(tr::now));
		check->setDisabled(!available);
		choose->setDisabled(!available);
		openRow->toggle(available && frame.canOpen(), anim::type::instant);
		listedRow->toggle(available && frame.canList(), anim::type::instant);
		listedAbout->toggle(available && frame.canList(), anim::type::instant);
		listed->setChecked(frame.listed, Ui::Checkbox::NotifyAboutChange::DontNotify);
		useDefault->toggle(available && frame.canUseDefault(), anim::type::instant);
		join->toggle(available && frame.canJoin(), anim::type::instant);
		if (available) {
			AcknowledgeSyncMagicProblem(session, frame);
		}
	};
	const auto edited = [=](SyncMagicResult result) {
		if (result.kind == SyncMagicResult::Kind::Unavailable && live()) {
			status->setText(tr::lng_purple_magic_not_saved(tr::now));
		}
	};

	check->setClickedCallback([=] {
		if (live()) {
			SyncMagicLookup(session, SyncMagicTrigger::Manual, true);
		}
	});
	openRow->entity()->setClickedCallback([=] {
		const auto frame = FrameOf(session);
		if (live() && frame.canOpen() && !OpenChat(session, *frame.chat)) {
			status->setText(tr::lng_purple_magic_open_failed(tr::now));
		}
	});
	listed->checkedChanges() | rpl::on_next([=](bool value) {
		const auto chat = live() ? SyncMagicChatOf(session) : nullptr;
		if (!chat) {
			return;
		}
		chat->list(value, crl::guard(box, [=](bool ok) {
			const auto weakStatus = QPointer(status);
			update();
			if (!ok && weakStatus) {
				weakStatus->setText(tr::lng_purple_magic_not_saved(tr::now));
			}
		}));
	}, box->lifetime());
	choose->setClickedCallback([=] {
		if (!live()) {
			return;
		}
		box->pushPage(ChooseChatBox, session, live, [=](PeerToken chat) {
			if (const auto magic = live() ? SyncMagicChatOf(session) : nullptr) {
				magic->choose(chat, crl::guard(box, edited));
			}
		});
	});
	useDefault->entity()->setClickedCallback([=] {
		if (const auto magic = live() ? SyncMagicChatOf(session) : nullptr) {
			magic->useDefault(crl::guard(box, edited));
		}
	});
	join->entity()->setClickedCallback([=] {
		if (!live()) {
			return;
		}
		box->confirm({
			.text = rpl::single(tr::lng_purple_magic_join_about(tr::now)),
			.confirmed = crl::guard(box, [=](Fn<void()> close) {
				close();
				if (!live()) {
					return;
				}
				SyncMagicJoin(session, crl::guard(box, [=](bool ok) {
					if (!ok) {
						status->setText(tr::lng_purple_magic_join_failed(tr::now));
					}
				}));
			}),
			.confirmText = tr::lng_purple_magic_join(),
		});
	});

	SyncMagicChanges() | rpl::on_next([=](Main::Session *changed) {
		if (changed == session.get()) {
			update();
		}
	}, box->lifetime());
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	update();
	if (live()) {
		SyncMagicLookup(session, SyncMagicTrigger::Screen, false);
	}
}

void SyncMagicChatBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		Fn<bool()> current) {
	SyncPage::Show(box, [=, current = std::move(current)](not_null<SyncPage*> page) {
		BuildSyncMagicPage(page, session, current);
	});
}

} // namespace Purple
