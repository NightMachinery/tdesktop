#include "purple/purple_control_posts.h"

#include "purple/purple_control.h"
#include "purple/purple_control_posts_ui.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "settings/settings_common.h"
#include "storage/storage_domain.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/format_values.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtWidgets/QApplication>

namespace Purple {
namespace {

constexpr auto kRefusalPause = crl::time(10 * 60 * 1000);
constexpr auto kAllowDelay = crl::time(700);

struct Question {
	QString key;
	QString chat;
	bool change = false;
	std::vector<Fn<void(bool)>> waiting;
};

struct Refusal {
	QString key;
	bool change = false;
	crl::time until = 0;
};

struct Desk {
	std::deque<Question> questions;
	std::vector<Refusal> refusals;
	bool showing = false;
};

[[nodiscard]] Desk &TheDesk() {
	static auto result = Desk();
	return result;
}

void ShowNextQuestion();

void Answer(bool approved, bool refused, bool locked = false) {
	auto &desk = TheDesk();
	if (desk.questions.empty()) {
		return;
	}
	const auto question = std::move(desk.questions.front());
	desk.questions.pop_front();
	desk.showing = false;
	if (approved) {
		ApproveControlPosts(question.key, question.change, locked);
	} else if (refused) {
		desk.refusals.push_back({
			question.key,
			question.change,
			crl::now() + kRefusalPause,
		});
	}
	for (const auto &done : question.waiting) {
		done(approved);
	}
	crl::on_main([] { ShowNextQuestion(); });
}

[[nodiscard]] QString HoursText(int hours) {
	if (hours > 24 && !(hours % 24)) {
		return tr::lng_days(tr::now, lt_count, hours / 24);
	}
	return tr::lng_purple_control_posts_hours(tr::now, lt_count, hours);
}

// Enter must not approve: the box can appear while the owner is typing.
void QuestionBox(not_null<Ui::GenericBox*> box, QString chat, bool change) {
	const auto shown = crl::now();
	const auto answered = box->lifetime().make_state<bool>(false);
	const auto answer = [=](bool approved, bool refused, bool locked = false) {
		if (!std::exchange(*answered, true)) {
			Answer(approved, refused, locked);
		}
	};
	const auto hours = HoursText(ControlApprovalHours());
	box->setTitle(tr::lng_purple_control_posts_request());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		change
			? tr::lng_purple_control_posts_request_change(
				tr::now,
				lt_chat,
				chat,
				lt_time,
				hours)
			: tr::lng_purple_control_posts_request_read(
				tr::now,
				lt_chat,
				chat,
				lt_time,
				hours),
		st::boxLabel));
	Ui::AddSkip(box->verticalLayout());
	const auto locked = Core::App().domain().local().hasLocalPasscode()
		? box->addRow(object_ptr<Ui::Checkbox>(
			box,
			tr::lng_purple_control_posts_locked(tr::now),
			false,
			st::defaultBoxCheckbox))
		: nullptr;
	box->setCloseByOutsideClick(false);
	box->addButton(tr::lng_purple_control_posts_allow(), [=] {
		if (crl::now() - shown < kAllowDelay) {
			return;
		}
		answer(true, false, locked && locked->checked());
		box->closeBox();
	});
	box->addButton(tr::lng_purple_control_posts_deny(), [=] {
		answer(false, true);
		box->closeBox();
	});
	box->boxClosing() | rpl::on_next([=] {
		answer(false, !Core::App().passcodeLocked());
	}, box->lifetime());
	box->lifetime().add([=] { answer(false, false); });
}

void ShowNextQuestion() {
	auto &desk = TheDesk();
	if (desk.showing || desk.questions.empty()) {
		return;
	}
	const auto window = Core::App().activeWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	if (!controller || Core::App().passcodeLocked()) {
		Answer(false, false);
		return;
	}
	desk.showing = true;
	const auto &question = desk.questions.front();
	controller->show(Box(QuestionBox, question.chat, question.change));
	QApplication::alert(window->widget());
}

[[nodiscard]] QString AccessText(const ControlPostChat &chat) {
	return chat.change
		? tr::lng_purple_control_posts_change(tr::now)
		: tr::lng_purple_control_posts_read(tr::now);
}

[[nodiscard]] QString ListText(ControlPostList list) {
	switch (list) {
	case ControlPostList::Ask: return tr::lng_purple_control_posts_ask(tr::now);
	case ControlPostList::Unlocked: return tr::lng_purple_control_posts_unlocked(tr::now);
	case ControlPostList::Locked: return tr::lng_purple_control_posts_locked(tr::now);
	}
	Unexpected("List in ListText.");
}

void ChatBox(not_null<Ui::GenericBox*> box, QString key, QString title) {
	const auto chats = ControlPostChats();
	const auto i = chats.find(key);
	const auto listed = (i != end(chats));
	const auto now = listed ? i->second : ControlPostChat();
	box->setTitle(rpl::single(title));
	const auto group = std::make_shared<Ui::RadiobuttonGroup>(int(now.list));
	for (const auto list : {
			ControlPostList::Ask,
			ControlPostList::Unlocked,
			ControlPostList::Locked }) {
		box->addRow(object_ptr<Ui::Radiobutton>(
			box,
			group,
			int(list),
			ListText(list),
			st::defaultBoxCheckbox));
		Ui::AddSkip(box->verticalLayout());
	}
	const auto change = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		tr::lng_purple_control_posts_allow_change(tr::now),
		now.change,
		st::defaultBoxCheckbox));
	const auto approvedUntil = [&](bool locked) {
		return std::max(
			ControlPostApprovedUntil(key, false, locked),
			ControlPostApprovedUntil(key, true, locked));
	};
	const auto until = approvedUntil(false);
	if (until) {
		Ui::AddSkip(box->verticalLayout());
		if (approvedUntil(true)) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_purple_control_posts_approved_locked(),
				st::boxLabel));
			Ui::AddSkip(box->verticalLayout());
		}
		const auto revoke = box->addRow(object_ptr<Ui::RoundButton>(
			box,
			tr::lng_purple_control_posts_revoke(
				lt_time,
				rpl::single(Ui::FormatDateTime(base::unixtime::parse(until)))),
			st::defaultLightButton));
		revoke->setClickedCallback([=] {
			SetControlPostChat(key, now);
			box->closeBox();
		});
	}
	box->addButton(tr::lng_settings_save(), [=] {
		SetControlPostChat(key, ControlPostChat{
			.list = ControlPostList(group->current()),
			.change = change->checked(),
		});
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	if (listed) {
		box->addLeftButton(tr::lng_purple_control_posts_remove(), [=] {
			SetControlPostChat(key, std::nullopt);
			box->closeBox();
		});
	}
}

void FillChats(
		not_null<Ui::GenericBox*> box,
		not_null<Ui::VerticalLayout*> rows,
		not_null<Main::Session*> session) {
	const auto prefix = QString::number(quint64(session->uniqueId())) + u'/';
	const auto chats = ControlPostChats();
	for (const auto list : {
			ControlPostList::Ask,
			ControlPostList::Unlocked,
			ControlPostList::Locked }) {
		Ui::AddSkip(rows);
		Ui::AddSubsectionTitle(rows, rpl::single(ListText(list)));
		auto empty = true;
		for (const auto &[key, chat] : chats) {
			if (chat.list != list || !key.startsWith(prefix)) {
				continue;
			}
			empty = false;
			const auto id = key.mid(prefix.size());
			const auto peer = session->data().peerLoaded(
				PeerId(id.toULongLong()));
			const auto title = peer ? peer->name() : id;
			::Settings::AddButtonWithLabel(
				rows,
				rpl::single(title),
				rpl::single(AccessText(chat)),
				st::settingsButtonNoIcon
			)->setClickedCallback([=, key = key] {
				box->uiShow()->showBox(Box(ChatBox, key, title));
			});
		}
		if (empty) {
			rows->add(
				object_ptr<Ui::FlatLabel>(
					rows,
					tr::lng_purple_control_posts_none(),
					st::defaultFlatLabel),
				st::boxRowPadding);
		}
	}
	rows->resizeToWidth(rows->width());
}

} // namespace

void AskControlPosts(
		not_null<PeerData*> peer,
		bool change,
		Fn<void(bool approved)> done) {
	auto &desk = TheDesk();
	const auto key = ControlSendExceptionKey(peer);
	const auto now = crl::now();
	desk.refusals.erase(
		ranges::remove_if(desk.refusals, [&](const Refusal &refusal) {
			return refusal.until <= now;
		}),
		end(desk.refusals));
	const auto refused = ranges::any_of(desk.refusals, [&](const Refusal &refusal) {
		return (refusal.key == key) && (refusal.change == change);
	});
	if (refused) {
		done(false);
		return;
	}
	const auto i = ranges::find_if(desk.questions, [&](const Question &question) {
		return (question.key == key) && (question.change == change);
	});
	if (i != end(desk.questions)) {
		i->waiting.push_back(std::move(done));
		return;
	}
	desk.questions.push_back({ key, peer->name(), change, { std::move(done) } });
	ShowNextQuestion();
}

void ControlPostChatsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session) {
	const auto weak = base::make_weak(session);
	box->setTitle(tr::lng_purple_control_posts_chats());
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_purple_control_send_username()));
	const auto add = [=](PeerData *peer) -> bool {
		if (!peer || Core::App().passcodeLocked()) {
			field->showError();
			return false;
		}
		const auto key = ControlSendExceptionKey(peer);
		const auto title = peer->name();
		field->setTextWithTags({});
		crl::on_main(box, [=] {
			box->uiShow()->showBox(Box(ChatBox, key, title));
		});
		return true;
	};
	const auto submit = [=] {
		const auto live = weak.get();
		const auto value = ParseControlDestination(
			field->getLastText().trimmed());
		if (!live || !value) {
			field->showError();
		} else if (value->kind == ControlDestinationKind::Saved) {
			add(live->user());
		} else if (value->kind == ControlDestinationKind::PeerId) {
			add(live->data().peerLoaded(PeerId(value->peerId)));
		} else {
			ResolveControlSendUsername(live, value->username, crl::guard(box, [=](PeerData *peer) {
				if (!add(peer)) {
					box->uiShow()->showToast(tr::lng_purple_control_send_unresolved(tr::now));
				}
			}));
		}
	};
	field->submits() | rpl::on_next(submit, field->lifetime());
	box->addButton(tr::lng_about_done(), [=] { box->closeBox(); });
	box->addButton(tr::lng_purple_control_send_add(), submit);
	box->addLeftButton(tr::lng_purple_control_send_choose(), [=] {
		if (const auto live = weak.get()) {
			box->uiShow()->showBox(Window::PrepareChooseRecipientBox(
				live,
				crl::guard(box, [=](not_null<Data::Thread*> thread) {
					return add(thread->peer());
				}),
				tr::lng_purple_control_posts_chats()));
		}
	});
	const auto rows = box->addRow(
		object_ptr<Ui::VerticalLayout>(box),
		style::margins());
	Ui::AddSkip(box->verticalLayout());
	Ui::AddDividerText(
		box->verticalLayout(),
		tr::lng_purple_control_posts_chats_about());
	ControlSettingsChanges() | rpl::on_next([=] {
		crl::on_main(rows, [=] {
			if (const auto live = weak.get()) {
				rows->clear();
				FillChats(box, rows, live);
			} else {
				box->closeBox();
			}
		});
	}, rows->lifetime());
}

void ControlApprovalHoursBox(not_null<Ui::GenericBox*> box) {
	const auto hours = std::vector<int>{ 1, 8, 24, 72, 168 };
	auto options = std::vector<QString>();
	for (const auto value : hours) {
		options.push_back(HoursText(value));
	}
	const auto i = ranges::find(hours, ControlApprovalHours());
	SingleChoiceBox(box, {
		.title = tr::lng_purple_control_posts_expiry(),
		.options = options,
		.initialSelection = (i != end(hours)) ? int(i - begin(hours)) : -1,
		.callback = [=](int index) { SetControlApprovalHours(hours[index]); },
	});
}

QString ControlApprovalHoursText() {
	return HoursText(ControlApprovalHours());
}

}
