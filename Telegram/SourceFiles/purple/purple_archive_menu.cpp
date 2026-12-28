#include "purple/purple_archive_menu.h"

#include "base/weak_ptr.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "purple/purple_archive_v2_boxes.h"
#include "purple/purple_archive_v2_service.h"
#include "purple/purple_picker.h"
#include "purple/purple_settings_editor.h"
#include "styles/style_media_player.h" // mediaPlayerMenuCheck
#include "styles/style_menu_icons.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

namespace Purple {
namespace {

// Rich text wraps in a tooltip, plain text stays on one long line.
QString Tip(const QString &text) {
	return u"<qt>"_q + text.toHtmlEscaped() + u"</qt>"_q;
}

} // namespace

void AddArchiveChatActions(not_null<Window::SessionController*> controller,
		Dialogs::EntryState request, const Window::PeerMenuCallback &callback) {
	const auto history = request.key.owningHistory();
	if (!history || request.key.sublist() || request.section == Dialogs::EntryState::Section::Scheduled
		|| request.section == Dialogs::EntryState::Section::ShortcutMessages || !PickerVisible(history)) return;
	const auto peer = ArchiveV2::Peer(history->peer->id);
	const auto name = PeerTokenText(peer);
	if (!name) return;
	const auto window = base::make_weak(controller.get());
	const auto lease = ArchiveV2::SessionLease(&controller->session());
	const auto current = [=] {
		const auto host = window.get();
		return host && lease && lease->live.load() && ArchiveV2::SessionLease(&host->session()) == lease
			&& host->window().maybeSession() == &host->session();
	};
	const auto change = [=](QString key, std::optional<SettingScalar> value) {
		if (!current()) return;
		const auto host = &window->window();
		const auto opening = CaptureWindowSettingsEditor(host, current);
		auto review = PrepareWindowSettingsEditorEdit(opening, std::vector<SettingsEdit>{
			SettingsEdit{ { u"archive"_q, u"chats"_q, *name, std::move(key) }, std::move(value) },
		});
		if (!review.review) {
			window->showToast(review.error);
			return;
		}
		RequestSettingsEditorApply(host, std::move(review.review), [=](SettingsEditorApplyResult result) {
			if (current() && !result.error.isEmpty()) window->showToast(result.error);
		});
	};
	const auto &policy = ArchiveV2::CurrentPolicy(&controller->session());
	const auto row = policy.chats.find(*name);
	const auto own = (row != policy.chats.end()) ? row->second : ArchiveV2::ChatPolicy();
	auto general = policy;
	general.chats.clear();
	const auto keepsByDefault = general.timedFor(ArchiveV2::Classify(history->peer)).download
		== ArchiveV2::TimedDownload::OnOpen;
	const auto fileLimit = QString::number(policy.ordinaryFileMiB);
	const auto fileSpace = QString::number(policy.totalMiB);
	const auto timedSpace = policy.timedMiB;

	const auto check = [](bool checked) {
		return checked ? &st::mediaPlayerMenuCheck : nullptr;
	};
	const auto fillTimed = [=](not_null<Ui::PopupMenu*> menu) {
		using Mode = ArchiveV2::TimedDownload;
		const auto add = [&](const QString &text, std::optional<Mode> mode) {
			menu->addAction(text, [=] {
				change(u"timed_download"_q, mode
					? std::make_optional(SettingScalar(ArchiveV2::TimedName(*mode)))
					: std::nullopt);
			}, check(own.timed == mode));
		};
		const auto keep = tr::lng_purple_archive_menu_timed_keep(tr::now);
		const auto never = tr::lng_purple_archive_menu_timed_never(tr::now);
		add(keep, Mode::OnOpen);
		add(never, Mode::Off);
		add(tr::lng_purple_archive_menu_timed_general(
			tr::now,
			lt_choice,
			keepsByDefault ? keep : never), std::nullopt);
	};
	const auto fill = [=](not_null<Ui::PopupMenu*> menu) {
		menu->setAttribute(Qt::WA_AlwaysShowToolTips);
		menu->addAction(tr::lng_purple_archive_menu_history(tr::now), [=] {
			if (current()) OpenArchivedMessages(window.get(), peer, false);
		}, &st::menuIconViewReplies)->setToolTip(
			Tip(tr::lng_purple_archive_menu_history_tip(tr::now)));
		menu->addAction(tr::lng_purple_archive_deleted(tr::now), [=] {
			if (current()) OpenArchivedMessages(window.get(), peer, true);
		}, &st::menuIconDelete)->setToolTip(
			Tip(tr::lng_purple_archive_menu_deleted_tip(tr::now)));
		menu->addSeparator();
		menu->addAction(tr::lng_purple_archive_menu_files(tr::now), [=] {
			change(u"ordinary_on_arrival"_q, SettingScalar(!own.ordinaryOnArrival));
		}, check(own.ordinaryOnArrival))->setToolTip(
			Tip(tr::lng_purple_archive_menu_files_tip(
				tr::now,
				lt_limit,
				fileLimit,
				lt_space,
				fileSpace)));
		const auto timed = menu->addAction(
			tr::lng_purple_archive_menu_timed(tr::now),
			Fn<void()>(),
			&st::menuIconTimer);
		timed->setToolTip(Tip(timedSpace
			? tr::lng_purple_archive_menu_timed_tip(
				tr::now,
				lt_space,
				QString::number(timedSpace))
			: tr::lng_purple_archive_menu_timed_no_space(tr::now)));
		fillTimed(menu->ensureSubmenu(timed, menu->st()));
	};
	callback(Window::PeerMenuCallback::Args{
		.text = tr::lng_purple_archive_menu(tr::now),
		.handler = nullptr,
		.icon = &st::menuIconStorage,
		.fillSubmenu = fill,
	});
}

}
