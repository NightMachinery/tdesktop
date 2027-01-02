#include "purple/purple_control.h"

#include "purple/purple_control_commands.h"
#include "purple/purple_control_posts_ui.h"
#include "purple/purple_control_send.h"
#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "main/main_session.h"
#include "base/weak_ptr.h"
#include "lang/lang_keys.h"
#include "settings/settings_builder.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_session_controller.h"
#include "window/window_peer_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Purple {
namespace {

void ConfirmAutomation(
		base::weak_ptr<Window::SessionController> window,
		quint64 token,
		bool second) {
	if (!window) { CancelControlConsent(token); return; }
	window->show(Ui::MakeConfirmBox({
		.text = second ? tr::lng_purple_control_confirm_twice(tr::now)
			: tr::lng_purple_control_confirm(tr::now),
		.confirmed = [=](Fn<void()> close) {
			close();
			if (!window) { CancelControlConsent(token); return; }
			if (second) {
				(void)ConfirmControlConsent(token);
			} else if (AdvanceControlConsent(token)) {
				ConfirmAutomation(window, token, true);
			}
		},
		.cancelled = [=](Fn<void()> close) { CancelControlConsent(token); close(); },
		.confirmText = tr::lng_purple_control_enable(),
		.title = tr::lng_purple_control_title(),
	}));
}

void SocketPathBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(tr::lng_purple_control_path());
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box, st::defaultInputField, Ui::InputField::Mode::SingleLine,
		tr::lng_purple_control_path_placeholder(), ConfiguredControlSocketPath()));
	box->setFocusCallback([=] { field->setFocusFast(); });
	const auto save = [=] {
		if (!SetControlSocketPath(field->getLastText())) { field->showError(); return; }
		box->closeBox();
	};
	field->submits() | rpl::on_next(save, field->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void SendExceptionsBox(not_null<Ui::GenericBox*> box, not_null<Main::Session*> session) {
	box->setTitle(tr::lng_purple_control_send_exceptions());
	const auto weak = base::make_weak(session);
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box, st::defaultInputField, Ui::InputField::Mode::SingleLine,
		tr::lng_purple_control_send_username()));
	const auto add = [=](PeerData *peer) {
		if (!peer || peer->isSelf() || Core::App().passcodeLocked()) {
			field->showError();
			return false;
		}
		SetControlSendException(ControlSendExceptionKey(peer), true);
		field->setTextWithTags({});
		return true;
	};
	const auto submit = [=] {
		const auto live = weak.get();
		const auto value = ParseControlDestination(field->getLastText().trimmed());
		if (!live || !value || value->kind != ControlDestinationKind::Username) {
			field->showError();
			return;
		}
		ResolveControlSendUsername(live, value->username, crl::guard(box, [=](PeerData *peer) {
			if (!add(peer)) {
				box->uiShow()->showToast(tr::lng_purple_control_send_unresolved(tr::now));
			}
		}));
	};
	field->submits() | rpl::on_next(submit, field->lifetime());
	box->addButton(tr::lng_purple_control_send_add(), submit);
	box->addLeftButton(tr::lng_purple_control_send_choose(), [=] {
		if (const auto live = weak.get()) {
			box->uiShow()->showBox(Window::PrepareChooseRecipientBox(
				live,
				crl::guard(box, [=](not_null<Data::Thread*> thread) {
					return add(thread->peer());
				}),
				tr::lng_purple_control_send_exceptions()));
		}
	});
	box->addButton(tr::lng_about_done(), [=] { box->closeBox(); });
	const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(box));
	const auto prefix = QString::number(quint64(session->uniqueId())) + u'/';
	ControlSettingsChanges() | rpl::on_next([=] {
		crl::on_main(rows, [=] {
			const auto live = weak.get();
			if (!live) {
				box->closeBox();
				return;
			}
			rows->clear();
			auto keys = ControlSendExceptions().values();
			std::sort(keys.begin(), keys.end());
			for (const auto &key : keys) {
				if (!key.startsWith(prefix)) {
					continue;
				}
				const auto id = key.mid(prefix.size());
				const auto peer = live->data().peerLoaded(PeerId(id.toULongLong()));
				const auto title = peer ? peer->name() : id;
				const auto remove = rows->add(object_ptr<Ui::RoundButton>(
					rows,
					tr::lng_purple_control_send_remove(lt_name, rpl::single(title)),
					st::defaultLightButton));
				remove->setClickedCallback([=] { SetControlSendException(key, false); });
			}
		});
	}, rows->lifetime());
}

rpl::producer<QString> GroupTitle(int index) {
	switch (index) {
	case 0: return tr::lng_purple_control_window();
	case 1: return tr::lng_purple_control_media_control();
	case 2: return tr::lng_purple_control_media_info();
	case 3: return tr::lng_purple_control_lock();
	case 4: return tr::lng_purple_control_emoji();
	case kControlSendGroup: return tr::lng_purple_control_send();
	default: return tr::lng_purple_control_posts();
	}
}

}

void BuildControlSettings(::Settings::Builder::SectionBuilder &builder) {
	builder.addDivider();
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"advanced/purple_control"_q,
		.title = tr::lng_purple_control_title(),
		.keywords = { u"purple"_q, u"automation"_q, u"socket"_q },
	});
	const auto controller = builder.controller();
	const auto window = controller ? base::make_weak(controller)
		: base::weak_ptr<Window::SessionController>();
	const auto master = builder.addButton({
		.id = u"advanced/purple_control_enabled"_q,
		.title = tr::lng_purple_control_title(),
		.st = &st::settingsButtonNoIcon,
		.toggled = ControlSettingsChanges() | rpl::map([] { return ControlAutomationEnabled(); }),
		.keywords = { u"automation"_q, u"control"_q },
	});
	if (master) {
		master->toggledValue() | rpl::filter([](bool enabled) {
			return enabled != ControlAutomationEnabled();
		}) | rpl::on_next([=](bool enabled) {
			if (!enabled) DisableControlAutomation();
			else ConfirmAutomation(window, BeginControlConsent(), false);
		}, master->lifetime());
	}
	builder.addDividerText(tr::lng_purple_control_about());
	builder.addButton({
		.id = u"advanced/purple_control_path"_q,
		.title = tr::lng_purple_control_path(),
		.st = &st::settingsButtonNoIcon,
		.label = ControlSettingsChanges() | rpl::map([] {
			const auto path = ConfiguredControlSocketPath();
			return path.isEmpty() ? tr::lng_purple_control_default(tr::now) : path;
		}),
		.onClick = [=] { if (window) window->show(Box(SocketPathBox)); },
		.keywords = { u"socket"_q, u"path"_q },
	});
	builder.addDividerText(ControlSocketStatusValue() | rpl::map([](const QString &status) {
		return status.isEmpty() ? tr::lng_purple_control_no_socket(tr::now) : status;
	}));
	for (auto index = 0; index < kControlGroupCount; ++index) {
		const auto toggle = builder.addButton({
			.id = u"advanced/purple_control_group_"_q + ControlGroupName(index),
			.title = GroupTitle(index),
			.st = &st::settingsButtonNoIcon,
			.toggled = ControlSettingsChanges() | rpl::map([=] { return ControlGroupEnabled(index); }),
			.keywords = { u"automation"_q, ControlGroupName(index) },
		});
		if (toggle) {
			toggle->toggledValue() | rpl::filter([=](bool value) {
				return value != ControlGroupEnabled(index);
			}) | rpl::on_next([=](bool value) {
				SetControlGroupEnabled(index, value);
			}, toggle->lifetime());
		}
		const auto addLocked = [&](ControlLockUnit unit, rpl::producer<QString> title) {
			const auto lockedToggle = builder.addButton({
				.id = u"advanced/purple_control_locked_"_q + QString::number(int(unit)),
				.title = std::move(title),
				.st = &st::settingsButtonNoIcon,
				.toggled = ControlSettingsChanges() | rpl::map([=] { return ControlAllowLocked(unit); }),
				.keywords = { u"automation"_q, u"locked"_q },
			});
			if (lockedToggle) {
				lockedToggle->toggledValue() | rpl::filter([=](bool value) {
					return value != ControlAllowLocked(unit);
				}) | rpl::on_next([=](bool value) {
					SetControlAllowLocked(unit, value);
				}, lockedToggle->lifetime());
			}
		};
		if (index == 2) {
			addLocked(ControlLockUnit::MusicInfo, tr::lng_purple_control_locked_music());
			addLocked(ControlLockUnit::VoiceInfo, tr::lng_purple_control_locked_voice());
		} else if (index == kControlSendGroup) {
			addLocked(ControlLockUnit::SendSaved, tr::lng_purple_control_send_saved_locked());
			addLocked(ControlLockUnit::SendOther, tr::lng_purple_control_send_other_locked());
			builder.addButton({
				.id = u"advanced/purple_control_send_exceptions"_q,
				.title = tr::lng_purple_control_send_exceptions(),
				.st = &st::settingsButtonNoIcon,
				.onClick = [=] {
					if (window) {
						window->show(Box(SendExceptionsBox, &window->session()));
					}
				},
				.keywords = { u"send"_q, u"locked"_q, u"exceptions"_q },
			});
		} else if (index == kControlPostsGroup) {
			builder.addButton({
				.id = u"advanced/purple_control_posts_chats"_q,
				.title = tr::lng_purple_control_posts_chats(),
				.st = &st::settingsButtonNoIcon,
				.onClick = [=] {
					if (window) {
						window->show(Box(ControlPostChatsBox, &window->session()));
					}
				},
				.keywords = { u"agents"_q, u"posts"_q, u"channels"_q },
			});
			builder.addButton({
				.id = u"advanced/purple_control_posts_expiry"_q,
				.title = tr::lng_purple_control_posts_expiry(),
				.st = &st::settingsButtonNoIcon,
				.label = ControlSettingsChanges() | rpl::map(ControlApprovalHoursText),
				.onClick = [=] {
					if (window) {
						window->show(Box(ControlApprovalHoursBox));
					}
				},
				.keywords = { u"agents"_q, u"approval"_q },
			});
		} else if (index != 3) {
			const auto unit = index == 0 ? ControlLockUnit::Window
				: index == 1 ? ControlLockUnit::MediaControl : ControlLockUnit::Emoji;
			addLocked(unit, tr::lng_purple_control_locked());
		}
	}
	builder.addDividerText(tr::lng_purple_control_groups_about(
	) | rpl::map([](const QString &text) {
		return text + u" Posts of public channels can be read, and nothing "
			"else, whenever Local automation is on."_q;
	}));
}

}
