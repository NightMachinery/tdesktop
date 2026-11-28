/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_sync_setup_box.h"

#include "purple/purple_sync_panel.h"

#include "purple/purple_sync_chat_service.h"
#include "purple/purple_notices.h"
#include "purple/purple_sync_chat_write.h"
#include "purple/purple_sync_magic_box.h"
#include "purple/purple_sync_magic_service.h"
#include "purple/purple_sync_history_guard.h"

#include "core/application.h"
#include "data/data_user.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "purple/purple_sync_account_inventory.h"
#include "purple/purple_sync_auto_service.h"
#include "purple/purple_sync_account_recovery.h"
#include "purple/purple_config.h"
#include "purple/purple_sync_config_apply.h"
#include "purple/purple_sync_config_publish.h"
#include "purple/purple_sync_config_review.h"
#include "purple/purple_sync_config_text.h"
#include "purple/purple_sync_review_box.h"
#include "purple/purple_sync_request_sender.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QDateTime>
#include <QtCore/QPointer>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <memory>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace Purple {
namespace {

using Action = SyncConfigBoxAction;

struct AccountChoice {
	base::weak_ptr<Main::Account> account;
	base::weak_ptr<Main::Session> session;
};

enum class CheckFollowup {
	None,
	Publish,
	PublishChanges,
	FinishSending,
	Share,
	Recovery,
};

struct UndoInfo {
	QString historyId;
	QString device;
	std::optional<AccountOperationTarget> target;
};

std::map<QString, std::optional<UndoInfo>> UndoByAccount;

struct ShareInfo {
	SyncConfigPublishRequest request;
	QString prefix;
};

struct SetupBoxState {
	std::vector<AccountChoice> choices;
	std::shared_ptr<Ui::RadiobuttonGroup> group;
	base::weak_ptr<Main::Account> selectedAccount;
	base::weak_ptr<Main::Session> selectedSession;
	std::unique_ptr<SyncAccountInventory> inventory;
	std::unique_ptr<SyncConfigPublish> publisher;
	std::optional<SyncAccountInventoryResult> completed;
	std::optional<DesktopSyncChatIo> route;
	Fn<bool()> routeCurrent;
	Fn<void()> refreshAuxiliary;
	SyncConfigSendQueue scanQueue = SyncConfigSendQueue::Empty;
	uint64_t scanPosts = 0;
	std::optional<SyncConfigReview> review;
	std::optional<AccountOperationTarget> scanTarget;
	std::optional<ShareInfo> share;
	std::optional<DesktopSyncRecovery> recovery;
	QDateTime checkedAt;
	QString progressPrefix;
	QString publishPrefix;
	SyncStatus *status = nullptr;
	SyncPage *page = nullptr;
	SyncRow *check = nullptr;
	SyncRow *reviewButton = nullptr;
	SyncRow *publish = nullptr;
	SyncRow *join = nullptr;
	SyncRow *recoveryButton = nullptr;
	SyncRow *undoButton = nullptr;
	SyncRow *useSynced = nullptr;
	SyncRow *useThisDevice = nullptr;
	Action currentAction = Action::None;
	uint64_t scanned = 0;
	uint64_t generation = 0;
	int selectedIndex = -1;
	bool running = false;
	bool publishing = false;
	bool asking = false;
	bool explicitJoin = false;
	base::weak_ptr<Main::Session> firstUseSession;
	std::optional<SyncFirstUseOutcome> firstUseOutcome;
};

std::optional<UndoInfo> &LastUndoFor(SetupBoxState &state) {
	const auto session = state.selectedSession.get();
	const auto key = session ? AccountKeyText(SessionAccountKey(session).environment,
		SessionAccountKey(session).userId) : std::nullopt;
	return UndoByAccount[key.value_or(QString())];
}

[[nodiscard]] QString AccountLabel(not_null<Main::Session*> session) {
	const auto user = session->user();
	const auto username = user->username();
	return username.isEmpty()
		? user->name()
		: u"%1 (@%2)"_q.arg(user->name(), username);
}

[[nodiscard]] QString Joined(const QString &first, const QString &second) {
	return first.isEmpty()
		? second
		: second.isEmpty()
		? first
		: (first + u"\n\n"_q + second);
}

[[nodiscard]] bool SelectedAvailable(const SetupBoxState &state) {
	const auto account = state.selectedAccount.get();
	const auto session = state.selectedSession.get();
	return session && CachedAccountSyncOperationsAllowed(session)
		&& account
		&& session
		&& !account->loggingOut()
		&& account->maybeSession() == session;
}

[[nodiscard]] bool Busy(const SetupBoxState &state) {
	return state.running || state.publishing;
}

// The checked route's lease still holds.
[[nodiscard]] bool RouteCurrent(const SetupBoxState &state, Main::Session *session) {
	return session && state.routeCurrent && state.routeCurrent();
}

[[nodiscard]] bool StillCurrent(
		const SetupBoxState &state,
		uint64_t generation) {
	return !Busy(state)
		&& state.generation == generation
		&& state.completed
		&& state.review
		&& SelectedAvailable(state);
}

[[nodiscard]] Action FollowupAction(CheckFollowup followup) {
	switch (followup) {
	case CheckFollowup::Publish: return Action::Publish;
	case CheckFollowup::PublishChanges: return Action::PublishChanges;
	case CheckFollowup::FinishSending: return Action::FinishSending;
	case CheckFollowup::None:
	case CheckFollowup::Share:
	case CheckFollowup::Recovery:
		break;
	}
	return Action::None;
}

[[nodiscard]] QString PublishDestination(const SetupBoxState &state) {
	const auto session = state.selectedSession.get();
	if (!session || !state.route) { return {}; }
	const auto chat = state.route->peer.chat;
	if (chat == PeerToken{}) { return tr::lng_purple_chat_self(tr::now); }
	const auto id = chat.kind == PeerTokenKind::User ? peerFromUser(UserId(chat.id))
		: chat.kind == PeerTokenKind::Chat ? peerFromChat(ChatId(chat.id))
		: peerFromChannel(ChannelId(chat.id));
	const auto peer = session->data().peerLoaded(id);
	return peer ? peer->name() : PeerTokenText(chat).value_or(QString());
}

[[nodiscard]] QString PublishResult(const SyncConfigPublishResult &result) {
	switch (result.status) {
	case SyncConfigPublishStatus::Confirmed:
		return u"Sent and confirmed: the settings record matches the selected "
			"sync chat (message %1)."_q.arg(result.messageId);
	case SyncConfigPublishStatus::AlreadySynced:
		return u"Nothing to send: the selected sync chat already has this device's "
			"current settings."_q;
	case SyncConfigPublishStatus::OutcomeUnknown:
		return u"Outcome unknown: Telegram may have accepted the document. "
			"Check again before trying anything else; nothing is retried "
			"automatically."_q;
	case SyncConfigPublishStatus::NeedsReview:
		return u"Not sent: a fresh check no longer allows this post, or the "
			"records are ambiguous. Check again."_q;
	case SyncConfigPublishStatus::AccountUnbound:
		return u"Account unbound: the local sync state no longer matches "
			"this account. Nothing was sent."_q;
	case SyncConfigPublishStatus::StoreError:
		return u"Store error: the local sync state could not be safely "
			"updated. Check again before trying anything else."_q;
	case SyncConfigPublishStatus::AccountUnavailable:
		return u"Account unavailable. Sending stopped; check again before "
			"trying anything else."_q;
	case SyncConfigPublishStatus::CloneDetected:
		return u"Needs review: this device's sync identity appears "
			"duplicated. Nothing was sent."_q;
	case SyncConfigPublishStatus::InvalidSettings:
		return u"settings.toml is missing, too large, or not valid TOML, so "
			"nothing was sent."_q;
	case SyncConfigPublishStatus::Incomplete:
		return u"The check before sending did not finish, so nothing was "
			"sent. Check again."_q;
	case SyncConfigPublishStatus::Cancelled:
		return u"Sending cancelled before anything was sent. Check again "
			"before trying again."_q;
	case SyncConfigPublishStatus::StillSending:
		return u"Not sent: an earlier copy of this settings post is still "
			"being sent, or failed to send, in the selected sync chat. Wait until it "
			"arrives and check again, or delete the failed copy there "
			"first."_q;
	}
	return u"Sending stopped. Check again before trying again."_q;
}

[[nodiscard]] QString ConfirmText(
		Action action,
		const SyncConfigReview &review) {
	switch (action) {
	case Action::Publish:
		return (review.bound
			? u"Send this device's settings to this account's selected "
				"sync chat? "_q
			: u"Start sync with this device's settings? This sends one copy "
				"of settings.toml to this account's selected sync chat, and this "
				"device can publish later changes there. "_q)
			+ SyncCloudDisclosureText();
	case Action::PublishChanges:
		return u"Send this device's current settings to this account's selected "
			"sync chat so your other devices can use them? "_q
			+ SyncCloudDisclosureText();
	case Action::FinishSending:
		return u"Finish the earlier settings post? This may confirm a record "
			"already in the selected sync chat without sending anything, or send the "
			"staged record once if a fresh check shows that is safe. "_q
			+ SyncCloudDisclosureText();
	case Action::Join: {
		if (review.local.status == SyncSettingsFileStatus::Absent && review.plan.offered.empty()) {
			return tr::lng_purple_sync_empty_join_confirm(tr::now) + u" "_q + SyncCloudDisclosureText();
		}
		auto names = std::vector<QString>();
		for (const auto &head : review.plan.same) {
			if (const auto record = FindSyncConfigHeadRecord(review, head)) {
				names.push_back(SyncDeviceName(*record));
			}
		}
		return u"Join sync for this account? %1 already has exactly these "
			"settings, so nothing is sent now. Settings you publish from this "
			"device later are sent to the selected sync chat. "_q.arg(
				SyncDeviceList(names))
			+ SyncCloudDisclosureText();
	}
	case Action::None:
	case Action::ReviewUpdate:
	case Action::Choose:
		break;
	}
	return QString();
}

void RefreshButtons(SetupBoxState &state) {
	const auto available = SelectedAvailable(state);
	const auto busy = Busy(state);
	if (!available && !busy && state.selectedSession) {
		state.status->setState(SyncPanel::Activity::Paused);
		state.status->setText(!SettingsStartupOwner()
			? tr::lng_purple_auto_owner(tr::now)
			: tr::lng_purple_account_sync_file_held(tr::now));
	}
	state.check->setLabel(state.running ? u"Cancel check"_q : u"Check now"_q);
	state.check->setDisabled(!state.running && (busy || !available));
	const auto recovery = state.recovery ? &*state.recovery : nullptr;
	state.recoveryButton->setShown(!busy && available && recovery
		&& (recovery->journalPresent || recovery->plan.offerStartAgain
			|| recovery->plan.status == SyncAccountRecoveryStatus::RootRelink));
	const auto canAct = !busy && available && state.review.has_value();
	const auto action = state.currentAction;
	const auto needsReview = canAct && (action == Action::ReviewUpdate || action == Action::Choose);
	const auto selectReview = needsReview && !state.reviewButton->shown();
	state.reviewButton->setShown(needsReview);
	state.join->setShown(canAct && action == Action::Join);
	const auto canPublish = canAct && (action == Action::Publish
		|| action == Action::PublishChanges || action == Action::FinishSending);
	state.publish->setLabel(action == Action::FinishSending
		? SyncConfigBoxActionText(action) : u"Publish this device"_q);
	state.publish->setDisabled(!canPublish);
	state.publish->setValue(canPublish || busy ? QString()
		: needsReview ? u"Review first"_q : u"Requires a fresh check"_q);
	state.undoButton->setShown(!busy && available && LastUndoFor(state).has_value());
	const auto asking = !busy && available && state.asking && state.completed.has_value();
	state.useSynced->setShown(asking);
	state.useThisDevice->setShown(asking);
	if (state.refreshAuxiliary) {
		state.refreshAuxiliary();
	}
	if (selectReview && state.reviewButton->shown()) {
		state.page->prefer(state.reviewButton);
	} else {
		state.page->refreshSelection();
	}
}

void ClearReview(SetupBoxState &state) {
	state.asking = false;
	state.completed.reset();
	state.recovery.reset();
	state.review.reset();
	state.currentAction = Action::None;
	++state.generation;
}

void SetStatus(SetupBoxState &state, const QString &text) {
	using Activity = SyncPanel::Activity;
	const auto session = state.selectedSession.get();
	const auto activity = !session ? Activity::ChooseAccount
		: Busy(state) && PendingSyncRequest(&session->mtp()) ? Activity::Waiting
		: state.publishing ? Activity::Publishing
		: state.running ? Activity::Checking
		: (state.recovery || (state.review && state.review->status != SyncConfigReviewStatus::Ready))
		? Activity::Paused
		: (state.asking || state.currentAction == Action::ReviewUpdate || state.currentAction == Action::Choose)
		? Activity::Review
		: Activity::Ready;
	state.status->setState(activity);
	state.status->setText(text);
	RefreshButtons(state);
}

void RefreshFirstUseStatus(SetupBoxState &state) {
	const auto session = state.selectedSession.get();
	const auto result = session ? SyncFirstUseResultOf(session) : std::nullopt;
	const auto outcome = result ? std::make_optional(result->outcome) : std::nullopt;
	const auto changed = state.firstUseSession.get() != session || state.firstUseOutcome != outcome;
	state.firstUseSession = state.selectedSession;
	state.firstUseOutcome = outcome;
	if (!changed || !result || !state.status || Busy(state) || !SelectedAvailable(state)
		|| (state.recovery && state.recovery->journalPresent)
		|| (state.review && state.review->status != SyncConfigReviewStatus::AccountUnavailable)) {
		return;
	}
	if (result->outcome == SyncFirstUseOutcome::Joined || result->outcome == SyncFirstUseOutcome::Published) {
		ClearReview(state);
		SetStatus(state, result->text);
	}
}

[[nodiscard]] SyncConfigReview BuildReview(
		Main::Account &account,
		Main::Session &session,
		const SyncAccountInventoryResult &inventory,
		QString &failure, PeerToken chat = {}) {
	auto review = ReviewSyncConfig(account, session, inventory, chat);
	if (review.status != SyncConfigReviewStatus::Ready
		|| !review.bound
		|| review.plan.verdict != ConfigSyncVerdict::Adopt) {
		return review;
	}
	const auto adopted = ApplySyncConfigChoice(
		account,
		session,
		inventory,
		review,
		std::nullopt);
	if (adopted.status != SyncConfigApplyStatus::Applied) {
		failure = SyncConfigApplyFailureText(adopted);
		return review;
	}
	return ReviewSyncConfig(account, session, inventory, chat);
}

// An unbound check of a chat other than Saved Messages that already holds another device's records.
// This device first joins that sync space on the worker, typed for this chat, and sends nothing; the
// bound review after it offers that device's settings or this device's.
[[nodiscard]] bool JoinsTypedChat(const SetupBoxState &state) {
	return state.review && state.route && state.route->peer.chat != PeerToken{}
		&& state.review->status == SyncConfigReviewStatus::Ready && !state.review->bound
		&& state.review->plan.verdict != ConfigSyncVerdict::Empty
		&& state.review->plan.verdict != ConfigSyncVerdict::Invalid;
}

[[nodiscard]] bool JoinsEmptyChat(const SetupBoxState &state) {
	return state.explicitJoin && state.review && !state.review->bound
		&& state.review->status == SyncConfigReviewStatus::Ready
		&& state.review->plan.verdict == ConfigSyncVerdict::Empty;
}

// Choosing settings before joining would initialize a Saved Messages ledger for this chat.
[[nodiscard]] bool UnboundTypedChoice(const SetupBoxState &state, const SyncConfigReview &review) {
	return !review.bound && state.route && state.route->peer.chat != PeerToken{};
}

void ShowReview(
		SetupBoxState &state,
		SyncAccountInventoryResult inventory,
		SyncConfigReview review,
		const QString &prefix) {
	const auto described = DescribeSyncConfigReview(review, state.checkedAt);
	NoteSyncConfigRefusal(review, true);
	state.completed = std::move(inventory);
	state.review = std::move(review);
	state.currentAction = described.action;
	if (state.review->status == SyncConfigReviewStatus::Ready && !state.review->bound
		&& state.review->local.status == SyncSettingsFileStatus::Absent
		&& !state.review->local.usingLastGood && state.review->plan.offered.empty()
		&& state.review->plan.verdict != ConfigSyncVerdict::Invalid) {
		state.currentAction = Action::Join;
	}
	const auto empty = JoinsEmptyChat(state);
	if (JoinsTypedChat(state) || empty) {
		state.currentAction = Action::Join;
	}
	++state.generation;
	SetStatus(state, Joined(prefix, empty
		? u"This sync chat has no settings yet. Join now and publish when you are ready."_q
		: described.text));
}

void StopForLostAccount(SetupBoxState &state) {
	const auto wasRunning = state.running;
	ClearReview(state);
	state.share.reset();
	state.publishPrefix = QString();
	state.selectedIndex = -1;
	state.selectedAccount = {};
	state.selectedSession = {};
	state.running = false;
	state.publishing = false;
	state.group->setValue(-1);
	if (wasRunning && state.inventory) {
		state.inventory->Cancel();
	}
	if (state.publisher) {
		state.publisher->Cancel();
	}
	SetStatus(
		state,
		u"Account unavailable. Reopen Settings sync to check again."_q);
	state.status->setState(SyncPanel::Activity::Paused);
}

void ReviewAgain(
		SetupBoxState &state,
		Fn<QString(bool staysLocal)> prefix) {
	const auto account = state.selectedAccount.get();
	const auto session = state.selectedSession.get();
	if (!state.completed || !SelectedAvailable(state)) {
		ClearReview(state);
		SetStatus(state, Joined(
			prefix(true),
			u"Use Check now to continue."_q));
		return;
	}
	auto inventory = *state.completed;
	auto failure = QString();
	auto review = BuildReview(*account, *session, inventory, failure,
		state.route ? state.route->peer.chat : PeerToken{});
	const auto staysLocal = !SyncSettingsMatchBase(review);
	ShowReview(
		state,
		std::move(inventory),
		std::move(review),
		Joined(prefix(staysLocal), failure));
}

void ReviewAgain(SetupBoxState &state, const QString &prefix) {
	ReviewAgain(state, [&](bool) { return prefix; });
}

void StartPublisher(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		SyncAccountInventoryResult inventory,
		SyncConfigPublishRequest request,
		const QString &prefix,
		const QString &progress, bool initializeOnly = false) {
	const auto account = state->selectedAccount.get();
	const auto session = state->selectedSession.get();
	if (!SelectedAvailable(*state) || !state->route || !RouteCurrent(*state, session)) {
		SetStatus(*state, u"The sync destination changed. Check it again before sending."_q);
		return;
	}
	const auto generation = state->generation;
	const auto origin = state->selectedSession;
	state->publishPrefix = Joined(prefix,
		tr::lng_purple_chat_title(tr::now) + u": "_q + PublishDestination(*state));
	state->publishing = true;
	SetStatus(*state, Joined(state->publishPrefix, progress));
	state->publisher = std::make_unique<SyncConfigPublish>(
		*account,
		*session,
		DesktopSyncChatInventory{ *state->route, std::move(inventory) },
		state->scanQueue,
		state->scanPosts,
		crl::guard(box, [=](SyncConfigPublishResult result) {
			if (!state->publishing) {
				return;
			}
			state->publishing = false;
			SetStatus(
				*state,
				Joined(
					base::take(state->publishPrefix),
					initializeOnly && result.status == SyncConfigPublishStatus::AlreadySynced
						? tr::lng_purple_sync_empty_join_done(tr::now) : PublishResult(result)));
		}),
		std::move(request),
		crl::guard(box, [=] {
			return origin && state->selectedSession.get() == origin.get()
				&& state->generation == generation && state->publishing;
		}), initializeOnly);
	state->publisher->Start();
}

void StartCheck(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		CheckFollowup followup,
		const QString &prefix = QString());

void ConfirmRecovery(not_null<SyncPage*> box, SetupBoxState *state) {
	if (!state->recovery || Busy(*state) || !SelectedAvailable(*state)) { return; }
	const auto review = *state->recovery;
	const auto origin = state->selectedSession;
	const auto relink = review.plan.status == SyncAccountRecoveryStatus::RootRelink && !review.journalPresent;
	const auto name = AccountLabel(origin.get());
	box->push([=](not_null<SyncPage*> confirm) {
		confirm->setTitle(rpl::single(relink ? tr::lng_purple_sync_relink(tr::now) : tr::lng_purple_sync_start_again(tr::now)));
		confirm->setFooter(u"select"_q, u"cancel"_q);
		const auto status = confirm->addStatus();
		status->setState(SyncPanel::Activity::Paused);
		status->setText(u"This account’s sync link needs attention."_q);
		confirm->addRow(object_ptr<Ui::FlatLabel>(confirm,
			(relink ? tr::lng_purple_sync_relink_confirm(tr::now) : tr::lng_purple_sync_reset_confirm(tr::now)).arg(name), st::boxLabel));
		const auto cancel = confirm->addButton(tr::lng_cancel(), [=] { confirm->closeBox(); });
		confirm->addButton(rpl::single(relink ? tr::lng_purple_sync_relink(tr::now) : tr::lng_purple_sync_start_again(tr::now)), crl::guard(box, [=] {
			if (!origin || state->selectedSession.get() != origin.get() || Busy(*state)
				|| !SelectedAvailable(*state) || !ValidateAccountSettingsOpenTarget(origin.get(), review.opening)) { return; }
			const auto result = relink ? SyncArchiveResult{ .ready = RelinkSyncAccount(*origin.get(), review, true) }
				: StartAgainSyncAccount(*origin.get(), review, true, Busy(*state));
			confirm->closeBox();
			if (result.ready) {
				if (!relink) { LastUndoFor(*state).reset(); }
				ReviewAgain(*state, relink ? tr::lng_purple_sync_relinked(tr::now) : tr::lng_purple_sync_reset_done(tr::now));
			} else {
				SetStatus(*state, result.partial ? tr::lng_purple_sync_reset_partial(tr::now) : tr::lng_purple_transfer_unavailable(tr::now));
			}
		}));
		confirm->setFocusCallback([=] { cancel->setFocus(); });
	});
}

void PrepareApply(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		uint64_t generation,
		Fn<void()> apply) {
	const auto origin = state->selectedSession;
	if (!StillCurrent(*state, generation) || !state->route
		|| !RouteCurrent(*state, origin.get())) {
		SetStatus(*state, u"The sync destination changed. Check it again."_q);
		return;
	}
	state->publishing = true;
	SetStatus(*state, u"Preparing this device's saved sync versions."_q);
	state->publisher = std::make_unique<SyncConfigPublish>(
		*state->selectedAccount.get(),
		*origin.get(),
		DesktopSyncChatInventory{ *state->route, *state->completed },
		state->scanQueue,
		state->scanPosts,
		crl::guard(box, [=, apply = std::move(apply)](SyncConfigPublishResult result) {
			if (!state->publishing || state->generation != generation
				|| state->selectedSession.get() != origin.get()) {
				return;
			}
			state->publishing = false;
			if (!SelectedAvailable(*state) || !RouteCurrent(*state, origin.get())) {
				StopForLostAccount(*state);
			} else if (result.status != SyncConfigPublishStatus::AlreadySynced) {
				ClearReview(*state);
				SetStatus(*state, PublishResult(result));
			} else {
				apply();
			}
		}),
		SyncConfigPublishRequest(),
		crl::guard(box, [=] {
			return origin && state->selectedSession.get() == origin.get()
				&& state->generation == generation && state->publishing
				&& RouteCurrent(*state, origin.get());
		}),
		true);
	state->publisher->Start();
}

void RunAction(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		Action action,
		bool prepared = false) {
	const auto account = state->selectedAccount.get();
	const auto session = state->selectedSession.get();
	if (!SelectedAvailable(*state)) {
		StopForLostAccount(*state);
		return;
	}
	if (action == Action::FinishSending) {
		auto inventory = *state->completed;
		ClearReview(*state);
		StartPublisher(
			box,
			state,
			std::move(inventory),
			SyncConfigPublishRequest{ .pendingOnly = true },
			QString(),
			u"Finishing the earlier settings post."_q);
		return;
	}
	if (action == Action::Join && !state->review->bound
		&& ((state->review->local.status == SyncSettingsFileStatus::Absent
			&& !state->review->local.usingLastGood && state->review->plan.offered.empty())
			|| JoinsTypedChat(*state) || JoinsEmptyChat(*state))) {
		auto inventory = *state->completed;
		ClearReview(*state);
		StartPublisher(box, state, std::move(inventory), {}, {},
			u"Joining sync without sending settings."_q, true);
		return;
	}
	if (action == Action::Publish || action == Action::PublishChanges) {
		const auto &review = *state->review;
		auto parents = std::vector<QString>();
		if (review.bound) {
			const auto choice = PlanConfigChoice(review.state, review.plan, std::nullopt);
			if (!choice || !choice->publish || !choice->adopt.empty()) {
				SetStatus(*state, u"Review the settings choice again before sending."_q); return;
			}
			parents = SyncConfigVersionKeys(choice->parents);
		} else if (review.plan.verdict != ConfigSyncVerdict::Empty) {
			SetStatus(*state, u"The selected chat already contains settings. Review them first."_q); return;
		}
		const auto request = SyncConfigPublishRequest{
			.expectedFingerprint = review.local.fingerprint, .expectedParents = parents };
		auto inventory = *state->completed;
		ClearReview(*state);
		StartPublisher(box, state, std::move(inventory), request, {},
			u"Publishing settings to the reviewed sync destination."_q);
		return;
	}
	if (UnboundTypedChoice(*state, *state->review)) {
		SetStatus(*state, u"Join sync in the selected chat first, then check again to choose settings."_q);
		return;
	}
	if (!prepared && state->review->bound) {
		PrepareApply(box, state, state->generation, [=] {
			RunAction(box, state, action, true);
		});
		return;
	}
	const auto applied = ApplySyncConfigChoice(
		*account,
		*session,
		*state->completed,
		*state->review,
		std::nullopt);
	if (applied.status != SyncConfigApplyStatus::Applied) {
		ClearReview(*state);
		SetStatus(*state, SyncConfigApplyFailureText(applied));
		return;
	} else if (action == Action::Join) {
		ReviewAgain(*state, u"Joined sync. Nothing was sent."_q);
		return;
	} else if (!applied.publishNeeded) {
		ReviewAgain(*state, u"Nothing needs to be sent."_q);
		return;
	}
	auto inventory = *state->completed;
	ClearReview(*state);
	StartPublisher(
		box,
		state,
		std::move(inventory),
		SyncConfigPublishRequest{
			.expectedFingerprint = applied.fingerprint,
			.expectedParents = applied.expectedParents,
		},
		QString(),
		u"Publishing this device's settings to the selected sync chat."_q);
}

void ConfirmAction(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		Action action) {
	if (!state->review) {
		return;
	}
	const auto generation = state->generation;
	const auto origin = state->selectedSession;
	const auto target = origin ? CaptureAccountSyncRouting(origin.get()) : std::nullopt;
	if (!target || !state->route || !RouteCurrent(*state, origin.get())) { return; }
	const auto text = (action == Action::Join && JoinsTypedChat(*state))
		? u"Join the sync space another device already uses in the selected chat? Nothing is "
			"sent now. Check again afterwards to choose between its settings and this "
			"device's. "_q + SyncCloudDisclosureText()
		: (action == Action::Join && JoinsEmptyChat(*state))
		? u"Join the selected sync chat? Nothing is sent now. "_q + SyncCloudDisclosureText()
		: ConfirmText(action, *state->review);
	box->confirm({
		.text = rpl::single(Joined(text,
			tr::lng_purple_chat_settings_disclosure(tr::now).arg(PublishDestination(*state)))),
		.confirmed = crl::guard(box, [=](Fn<void()> close) {
			close();
			if (!origin || origin.get() != state->selectedSession.get()
				|| !AccountSyncRoutingCurrent(origin.get(), *target) || !SelectedAvailable(*state)) {
				StopForLostAccount(*state);
			} else if (!StillCurrent(*state, generation)) {
				SetStatus(*state, u"The check result changed, so nothing "
					"was done. Check again."_q);
			} else {
				RunAction(box, state, action);
			}
		}),
		.confirmText = rpl::single(action == Action::Publish || action == Action::PublishChanges
			? u"Publish to %1"_q.arg(PublishDestination(*state))
			: SyncConfigBoxActionText(action)),
		.title = (action == Action::Publish || action == Action::PublishChanges)
			? u"Publish this device"_q : SyncConfigBoxActionText(action),
		.activity = action == Action::Publish || action == Action::PublishChanges
			? std::make_optional(SyncPanel::Activity::ReadyToPublish) : std::nullopt,
		.detail = (action == Action::Publish || action == Action::PublishChanges)
			? u"One revision will be sent to %1."_q.arg(PublishDestination(*state)) : QString(),
	});
}

void RunFirstUse(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		SyncFirstUseChoice choice) {
	const auto session = state->selectedSession.get();
	if (!SelectedAvailable(*state) || !state->route || !state->completed || !RouteCurrent(*state, session)) {
		ClearReview(*state);
		SetStatus(*state, tr::lng_purple_sync_first_failed(tr::now));
		return;
	}
	const auto inventory = DesktopSyncChatInventory{ *state->route, *state->completed };
	const auto origin = state->selectedSession;
	const auto generation = ++state->generation;
	state->asking = false;
	state->publishing = true;
	SetStatus(*state, tr::lng_purple_sync_first_running(tr::now));
	RunSyncFirstUse(session, (choice == SyncFirstUseChoice::None) ? std::make_optional(inventory) : std::nullopt, choice, crl::guard(box, [=](SyncFirstUseResult result) {
		if (!state->publishing || state->generation != generation || state->selectedSession.get() != origin.get()) {
			return;
		}
		state->publishing = false;
		if (result.outcome == SyncFirstUseOutcome::Asking) {
			state->asking = true;
			SetStatus(*state, result.text);
		} else if (result.outcome == SyncFirstUseOutcome::Waiting
			|| result.outcome == SyncFirstUseOutcome::Failed) {
			SetStatus(*state, result.text);
		} else {
			StartCheck(box, state, CheckFollowup::None, result.text);
		}
	}));
}

[[nodiscard]] bool FirstUse(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		const SyncAccountInventoryResult &inventory) {
	const auto session = state->selectedSession.get();
	const auto bound = session ? SyncMagicBound(session) : std::nullopt;
	const auto target = session ? AccountSyncInspectionTarget(session) : std::nullopt;
	if (!bound || !target || !state->route || state->route->peer.chat != *bound) { return false; }
	const auto first = ReviewSyncFirstUse(target->files, inventory);
	if (first.settled) {
		ClearSyncFirstUseMark(target->files);
	}
	if (first.need == SyncFirstUseNeed::None || !first.action) { return false; }
	state->completed = inventory;
	if (*first.action == SyncFirstUseAction::Ask) {
		state->asking = true;
		SetStatus(*state, tr::lng_purple_sync_first_ask(tr::now));
	} else {
		RunFirstUse(box, state, SyncFirstUseChoice::None);
	}
	return true;
}

void OnInventory(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		SyncAccountInventoryResult result,
		CheckFollowup followup) {
	state->running = false;
	state->scanned = result.scan.scannedCount;
	state->checkedAt = QDateTime::currentDateTime();
	const auto account = state->selectedAccount.get();
	const auto session = state->selectedSession.get();
	if (followup == CheckFollowup::Share) {
		const auto share = base::take(state->share);
		ClearReview(*state);
		if (!share) {
			SetStatus(*state, u"Nothing to share. Check again."_q);
			return;
		}
		StartPublisher(
			box,
			state,
			std::move(result),
			share->request,
			share->prefix,
			u"Sharing the chosen settings to the selected sync chat."_q);
		return;
	}
	if (followup == CheckFollowup::None && !state->explicitJoin && FirstUse(box, state, result)) {
		return;
	}
	auto recovery = InspectSyncAccountRecovery(*session, &result);
	if (recovery && recovery->plan.status == SyncAccountRecoveryStatus::AutoRelink
		&& !recovery->journalPresent && RelinkSyncAccount(*session, *recovery, false)) {
		recovery = InspectSyncAccountRecovery(*session, &result);
	}
	auto failure = QString();
	auto review = BuildReview(*account, *session, result, failure,
		state->route ? state->route->peer.chat : PeerToken{});
	const auto described = DescribeSyncConfigReview(review, state->checkedAt);
	const auto expected = FollowupAction(followup);
	const auto matches = (expected != Action::None)
		&& (described.action == expected);
	const auto prefix = (expected == Action::None || matches)
		? failure
		: Joined(
			(review.status == SyncConfigReviewStatus::Ready)
				? u"The selected sync chat or this device changed since the last "
					"check, so nothing was sent."_q
				: u"Nothing was sent."_q,
			failure);
	state->recovery = std::move(recovery);
	ShowReview(*state, std::move(result), std::move(review), prefix);
	if (followup == CheckFollowup::Recovery && state->recovery) { ConfirmRecovery(box, state); }
	if (matches) {
		ConfirmAction(box, state, expected);
	}
}

void StartCheck(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		CheckFollowup followup,
		const QString &prefix) {
	const auto session = state->selectedSession.get();
	if (!SelectedAvailable(*state)) {
		StopForLostAccount(*state);
		return;
	}
	const auto status = SyncChatStatusOf(session);
	const auto lease = status.complete && status.phase == DesktopSyncChatPhase::Use
		&& !status.postingHeld && status.chat
		? SyncChatIoForPost(session, *status.chat) : std::nullopt;
	if (!lease || !lease->current || !lease->current()) {
		EnsureSyncChatResolved(session);
		SetStatus(*state, u"Choose a sync chat, then use Check now."_q);
		return;
	}
	MoveSyncStateToBoundChat(session);
	state->route = lease->route;
	state->routeCurrent = lease->current;
	ClearReview(*state);
	state->inventory.reset();
	state->running = true;
	state->scanned = 0;
	state->progressPrefix = prefix;
	const auto progressText = [=](uint64_t count) {
		return Joined(state->progressPrefix,
			u"%1 scanned."_q.arg(QString::number(count)));
	};
	SetStatus(*state, progressText(0));
	const auto chosenAccount = state->selectedAccount;
	const auto chosenSession = state->selectedSession;
	const auto routing = CaptureAccountSyncRouting(session);
	if (!routing) { StopForLostAccount(*state); return; }
	const auto route = *state->route;
	const auto routeCurrent = state->routeCurrent;
	state->inventory = std::make_unique<SyncAccountInventory>(
		session, route,
		crl::guard(box, [=](uint64_t count) {
			if (state->running) {
				state->scanned = count;
				if (chosenSession && !PendingSyncRequest(&chosenSession.get()->mtp())) {
					state->status->setState(SyncPanel::Activity::Checking);
					state->status->setText(progressText(count));
				}
			}
		}),
		crl::guard(box, [=](DesktopSyncChatInventory result) {
			if (!state->running) {
				return;
			}
			if (chosenAccount.get() != state->selectedAccount.get()
				|| chosenSession.get() != state->selectedSession.get()) {
				return;
			}
			if (!chosenAccount || !chosenSession
				|| chosenAccount->loggingOut()
				|| chosenAccount->maybeSession() != chosenSession.get()
				|| !AccountSyncRoutingCurrent(chosenSession.get(), *routing) || !routeCurrent()
				|| !CompatibleDesktopSyncChatIo(route, result.route)) {
				StopForLostAccount(*state);
				return;
			}
			OnInventory(box, state, std::move(result.inventory), followup);
		}), routeCurrent, routing);
	state->scanQueue = SyncConfigSendQueueOf(not_null{ session }, route.peer.chat);
	state->scanPosts = SyncConfigPostsStarted(not_null{ session }, route.peer.chat);
	state->inventory->Start();
}

void ApplyChoice(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		uint64_t generation,
		std::optional<QString> key,
		const AccountTransferReview &replacement,
		bool prepared = false,
		SyncConfigChoiceMode mode = SyncConfigChoiceMode::Version) {
	if (!SelectedAvailable(*state)) {
		StopForLostAccount(*state);
		return;
	} else if (!StillCurrent(*state, generation)) {
		SetStatus(*state, u"The check result changed or a check is running, "
			"so nothing was done. Check again."_q);
		return;
	}
	const auto account = state->selectedAccount.get();
	const auto session = state->selectedSession.get();
	const auto review = *state->review;
	if (UnboundTypedChoice(*state, review)) {
		SetStatus(*state, u"Join sync in the selected chat first, then check again to choose settings."_q);
		return;
	}
	if (!prepared && review.bound) {
		PrepareApply(box, state, generation, [=] {
			ApplyChoice(box, state, generation, key, replacement, true, mode);
		});
		return;
	}
	const auto applied = ApplySyncConfigChoice(
		*account,
		*session,
		*state->completed,
		review,
		key,
		&replacement,
		nullptr,
		mode);
	const SyncConfigHeadRecord *record = nullptr;
	for (const auto &head : review.plan.offered) {
		if (key && head.key == *key) {
			record = FindSyncConfigHeadRecord(review, head);
		}
	}
	const auto device = record ? SyncDeviceName(*record) : u"another device"_q;
	if (applied.wroteFile) {
		LastUndoFor(*state) = applied.undoAvailable
			? std::make_optional(UndoInfo{ applied.historyId, device, AccountSyncTarget(state->selectedSession.get()) })
			: std::nullopt;
	}
	if (applied.status != SyncConfigApplyStatus::Applied) {
		ClearReview(*state);
		SetStatus(*state, SyncConfigApplyFailureText(applied));
		return;
	}
	auto prefix = applied.joined ? u"Joined sync."_q : QString();
	if (mode == SyncConfigChoiceMode::Merge) {
		ReviewAgain(*state, Joined(prefix, applied.wroteFile
			? u"Merged settings saved on this device. The previous file is in History."_q
			: u"The settings already match the reviewed merge."_q));
		return;
	}
	if (applied.wroteFile) {
		const auto msg = u"Settings updated from %1."_q.arg(device);
		const auto boxShow = box->uiShow();
		ShowPurpleAck({
			.session = state->selectedSession.get(),
			.scope = u"Sync across devices"_q,
			.text = msg,
			.severity = ModalNotices::NoticeSeverity::Info,
			.fallbackToast = [=] { if (boxShow && boxShow->valid()) { boxShow->showToast(msg); } },
		});
		prefix = Joined(prefix, applied.undoAvailable
			? u"Settings updated from %1. The previous file is in History, "
				"and Undo puts it back."_q.arg(device)
			: (review.local.status == SyncSettingsFileStatus::Absent)
			? u"Settings updated from %1. This device had no settings.toml "
				"before, so there is nothing to undo."_q.arg(device)
			: u"Settings updated from %1. The previous file is in History, "
				"but it is not valid UTF-8 text, so Undo cannot put it "
				"back."_q.arg(device));
	}
	const auto choosing = (review.plan.verdict == ConfigSyncVerdict::Choose)
		|| (review.plan.verdict == ConfigSyncVerdict::Conflict);
	if (choosing && applied.publishNeeded) {
		state->share = ShareInfo{
			.request = {
				.expectedFingerprint = applied.fingerprint,
				.expectedParents = applied.expectedParents,
			},
			.prefix = prefix,
		};
		StartCheck(box, state, CheckFollowup::Share, prefix);
		return;
	}
	ReviewAgain(*state, prefix);
}

void OpenReview(not_null<SyncPage*> box, SetupBoxState *state) {
	if (!state->review || Busy(*state)) {
		return;
	}
	const auto generation = state->generation;
	const auto origin = state->selectedSession;
	const auto target = origin ? AccountSettingsOpenTargetFor(origin.get(), SettingsOpenRole::Own) : std::nullopt;
	if (!target) { return; }
	const auto proposed = state->review->local.status == SyncSettingsFileStatus::Present
		? state->review->local.text : QByteArray("version = 2\n");
	const auto replacement = ReviewAccountTransfer(origin.get(), proposed);
	if (!replacement) {
		SetStatus(*state, tr::lng_purple_transfer_unavailable(tr::now));
		return;
	}
	box->pushPage(SyncConfigReviewBox, SyncConfigReviewBoxArgs{
		.review = *state->review,
		.listNotes = CaptureOwnListPreviewNotes(origin.get()),
		.replacement = *replacement,
		.choose = crl::guard(box, [=](std::optional<QString> key, AccountTransferReview chosen) {
			if (!origin || state->selectedSession.get() != origin.get()
				|| !ValidateAccountSettingsOpenTarget(origin.get(), *target)) { return; }
			ApplyChoice(box, state, generation, std::move(key), chosen);
		}),
		.merge = crl::guard(box, [=](QString key, AccountTransferReview chosen) {
			if (!origin || state->selectedSession.get() != origin.get()
				|| !ValidateAccountSettingsOpenTarget(origin.get(), *target)) { return; }
			ApplyChoice(box, state, generation, std::move(key), chosen, false, SyncConfigChoiceMode::Merge);
		}),
	});
}

[[nodiscard]] SyncHistoryReview HistoryReviewFor(
		not_null<SyncPage*> box,
		SetupBoxState *state) {
	const auto origin = state->selectedSession;
	const auto opening = origin ? AccountSettingsOpenTargetFor(origin.get(), SettingsOpenRole::Own) : std::nullopt;
	return crl::guard(box, [=](const QByteArray &bytes) -> std::optional<AccountTransferReview> {
		if (!opening || !origin || origin.get() != state->selectedSession.get()
			|| !ValidateAccountSettingsOpenTarget(origin.get(), *opening)) { return std::nullopt; }
		return ReviewAccountTransfer(origin.get(), bytes);
	});
}

void ConfirmUndo(not_null<SyncPage*> box, SetupBoxState *state) {
	if (!LastUndoFor(*state) || Busy(*state) || !SelectedAvailable(*state)) { return; }
	const auto undo = *LastUndoFor(*state);
	const auto origin = state->selectedSession;
	if (!undo.target || !ValidateAccountSyncTarget(origin.get(), *undo.target)) { return; }
	const auto access = AccountSyncHistoryAccess(origin.get(), *undo.target);
	const auto entries = ListSyncConfigHistory(access);
	const auto entry = std::find_if(entries.begin(), entries.end(), [&](const auto &value) {
		return value.id == undo.historyId;
	});
	if (entry == entries.end()) { return; }
	box->pushPage(SyncConfigHistoryEntryBox, access, *entry,
		HistoryReviewFor(box, state),
		crl::guard(box, [=](const SyncConfigHistoryEntry &entry, const AccountTransferReview &replacement) {
			if (!origin || origin.get() != state->selectedSession.get() || Busy(*state)
				|| !SelectedAvailable(*state) || !LastUndoFor(*state)
				|| LastUndoFor(*state)->historyId != undo.historyId
				|| !ValidateAccountSyncTarget(origin.get(), *undo.target)) { return false; }
			const auto result = RestoreSyncConfigHistory(*origin.get(), entry.id,
				SyncConfigHistoryReason::BeforeUndo, replacement);
			if (SyncConfigUndoFinished(result)) { LastUndoFor(*state).reset(); }
			if (result.status == SyncConfigRestoreStatus::Restored) {
				const auto msg = u"Previous settings are back."_q;
				const auto boxShow = box->uiShow();
				ShowPurpleAck({
					.session = origin.get(),
					.scope = u"Sync across devices"_q,
					.text = msg,
					.severity = ModalNotices::NoticeSeverity::Info,
					.fallbackToast = [=] { if (boxShow && boxShow->valid()) { boxShow->showToast(msg); } },
				});
				ReviewAgain(*state, SyncConfigUndoneText);
			} else {
				SetStatus(*state, SyncConfigRestoreText(result, entry));
			}
			return true;
		}), Fn<void()>(), CaptureOwnListPreviewNotes(origin.get()), u"Undo"_q);
}

[[nodiscard]] bool RestoreFromHistory(
		not_null<SyncPage*> box,
		SetupBoxState *state,
		const SyncConfigHistoryEntry &entry,
		const AccountTransferReview &replacement) {
	if (Busy(*state) || !SelectedAvailable(*state)) {
		const auto msg = u"Wait for the check or post to finish, then try again."_q;
		const auto boxShow = box->uiShow();
		ShowPurpleAck({
			.session = state->selectedSession.get(),
			.scope = u"Sync across devices"_q,
			.text = msg,
			.severity = ModalNotices::NoticeSeverity::Warning,
			.fallbackToast = [=] { if (boxShow && boxShow->valid()) { boxShow->showToast(msg); } },
		});
		return false;
	}
	const auto result = RestoreSyncConfigHistory(
		*state->selectedSession.get(), entry.id,
		SyncConfigHistoryReason::BeforeRestore, replacement);
	if (result.status == SyncConfigRestoreStatus::Restored) {
		LastUndoFor(*state).reset();
		const auto msg = u"Settings restored."_q;
		const auto boxShow = box->uiShow();
		ShowPurpleAck({
			.session = state->selectedSession.get(),
			.scope = u"Sync across devices"_q,
			.text = msg,
			.severity = ModalNotices::NoticeSeverity::Info,
			.fallbackToast = [=] { if (boxShow && boxShow->valid()) { boxShow->showToast(msg); } },
		});
		ReviewAgain(*state, [&](bool staysLocal) {
			return SyncConfigRestoreText(result, entry, staysLocal);
		});
	} else {
		SetStatus(*state, SyncConfigRestoreText(result, entry));
	}
	return true;
}

void RunCurrentAction(not_null<SyncPage*> box, SetupBoxState *state) {
	if (!state->review || Busy(*state)) {
		return;
	} else if (!SelectedAvailable(*state)) {
		StopForLostAccount(*state);
		return;
	}
	switch (state->currentAction) {
	case Action::Publish:
		StartCheck(box, state, CheckFollowup::Publish);
		break;
	case Action::PublishChanges:
		StartCheck(box, state, CheckFollowup::PublishChanges);
		break;
	case Action::FinishSending:
		StartCheck(box, state, CheckFollowup::FinishSending);
		break;
	case Action::Join:
		ConfirmAction(box, state, Action::Join);
		break;
	case Action::ReviewUpdate:
	case Action::Choose:
		OpenReview(box, state);
		break;
	case Action::None:
		break;
	}
}

} // namespace

void NoteAutomaticSyncApply(not_null<Main::Session*> session, const SyncConfigApplyResult &result) {
	const auto key = AccountKeyText(SessionAccountKey(session).environment, SessionAccountKey(session).userId);
	if (key && result.wroteFile) {
		UndoByAccount[*key] = result.undoAvailable
			? std::make_optional(UndoInfo{ result.historyId, tr::lng_purple_auto_remote(tr::now), AccountSyncTarget(session) })
			: std::nullopt;
	}
}

void BuildSyncSetupPage(
		not_null<SyncPage*> box,
		Main::Session *preferred,
		bool explicitJoin) {
	box->setTitle(rpl::single(u"Settings sync"_q));
	box->setFooter(u"open"_q, u"close"_q, u"c s a p h r"_q);
	const auto state = box->lifetime().make_state<SetupBoxState>();
	state->page = box;
	state->explicitJoin = explicitJoin;
	SyncRequestChanges() | rpl::on_next([=](MTP::Instance *instance) {
		const auto session = state->selectedSession.get();
		if (session && &session->mtp() == instance && (state->publishing || state->running)) {
			if (const auto pending = PendingSyncRequest(instance)) {
				SetStatus(*state, Joined(state->progressPrefix, SyncRequestWaitText(*pending)));
			}
		}
	}, box->lifetime());
	const auto group = std::make_shared<Ui::RadiobuttonGroup>();
	state->group = group;
	const auto &domain = Core::App().domain();
	for (const auto &[index, account] : domain.accounts()) {
		if (const auto session = account->maybeSession()) {
			if (!preferred || (!explicitJoin && session == preferred)) {
				EnsureSyncChatResolved(session, true);
			}
			state->choices.push_back({
				base::make_weak(account.get()),
				base::make_weak(session),
			});

		}
	}

	const auto preferredIndex = ranges::find_if(state->choices, [=](const AccountChoice &choice) {
		return preferred && choice.session.get() == preferred;
	});
	if (state->choices.size() == 1 || preferredIndex != end(state->choices)) {
		const auto index = (state->choices.size() == 1) ? 0 : int(preferredIndex - begin(state->choices));
		group->setValue(index);
		state->selectedIndex = index;
		state->selectedAccount = state->choices[index].account;
		state->selectedSession = state->choices[index].session;
	}

	const auto chooseAccount = [=] {
		box->push([=](not_null<SyncPage*> page) {
			page->setTitle(rpl::single(u"Choose an account"_q));
			page->setContext(QString(), QString());
			for (auto i = 0; i != int(state->choices.size()); ++i) {
				const auto session = state->choices[i].session.get();
				if (!session) {
					continue;
				}
				const auto frame = SyncMagicChatOf(session);
				const auto caption = frame
					? SyncMagicChatCaption(session, SyncMagicFrameOf(frame->last(), frame->binding()))
					: QString();
				page->addButton(rpl::single(AccountLabel(session)), [=] {
					const auto choose = state->group;
					const auto weak = QPointer(box.get());
					page->closeBox();
					if (weak) {
						choose->setValue(i);
					}
				}, {}, caption);
			}
			page->addButton(tr::lng_cancel(), [=] { page->closeBox(); });
		});
	};
	state->status = box->addStatus();
	const auto initial = state->choices.empty()
		? u"Sign in to an account before checking."_q
		: QString();
	state->reviewButton = box->addButton(rpl::single(u"Review incoming settings"_q), [=] {
		RunCurrentAction(box, state);
	}, u'r');
	state->reviewButton->setShown(false);
	state->check = box->addButton(rpl::single(u"Check now"_q), [=] {
		if (state->running && state->inventory) {
			const auto sharing = state->share.has_value();
			ClearReview(*state);
			state->share.reset();
			state->running = false;
			state->inventory->Cancel();
			SetStatus(*state, sharing
				? u"Sharing cancelled. The chosen settings stayed on this device."_q
				: u"Check cancelled."_q);
		} else if (!Busy(*state)) {
			StartCheck(box, state, CheckFollowup::None);
		}
	}, u'c');
	const auto chatButton = box->addButton(tr::lng_purple_chat_title(), [=] {
		if (Busy(*state) || !SelectedAvailable(*state)) {
			return;
		}
		const auto origin = state->selectedSession;
		const auto weak = QPointer<SyncPage>(box.get());
		box->pushPage(BuildSyncMagicPage, origin.get(), [=] {
			return weak && origin && state->selectedSession.get() == origin.get()
				&& SelectedAvailable(*state) && !Busy(*state);
		});
	}, u's');
	const auto automatic = box->addButton(rpl::single(u"Automatic sync"_q), [=] {
		const auto session = state->selectedSession.get();
		if (!session || Busy(*state) || !SelectedAvailable(*state)) {
			return;
		}
		if (SetAutomaticSettingsSync(session, !AutomaticSettingsSyncEnabled(session))) {
			RefreshButtons(*state);
		} else {
			SetStatus(*state, tr::lng_purple_auto_invalid(tr::now));
		}
	}, u'a');
	state->publish = box->addButton(rpl::single(u"Publish this device"_q), [=] {
		RunCurrentAction(box, state);
	}, u'p');
	const auto history = box->addButton(rpl::single(u"Settings history"_q), nullptr, u'h');
	state->join = box->addButton(rpl::single(u"Join sync"_q), [=] {
		RunCurrentAction(box, state);
	});
	state->useSynced = box->addButton(tr::lng_purple_sync_first_synced(), [=] {
		if (state->asking && !Busy(*state)) {
			RunFirstUse(box, state, SyncFirstUseChoice::Synced);
		}
	});
	state->useThisDevice = box->addButton(tr::lng_purple_sync_first_this_device(), [=] {
		if (state->asking && !Busy(*state)) {
			RunFirstUse(box, state, SyncFirstUseChoice::ThisDevice);
		}
	});
	state->recoveryButton = box->addButton(tr::lng_purple_sync_recovery(), [=] {
		StartCheck(box, state, CheckFollowup::Recovery);
	});
	state->undoButton = box->addButton(rpl::single(u"Undo last update"_q), [=] {
		ConfirmUndo(box, state);
	});
	if (state->choices.size() > 1) {
		box->addButton(rpl::single(u"Choose an account"_q), chooseAccount);
	}
	box->addButton(rpl::single(u"About settings sync"_q), [=] {
		box->push([=](not_null<SyncPage*> page) {
			page->setTitle(rpl::single(u"About settings sync"_q));
			page->addRow(object_ptr<Ui::FlatLabel>(page,
				tr::lng_purple_auto_description(tr::now), st::boxLabel));
			if (!state->status->text().isEmpty()) {
				page->addRow(object_ptr<Ui::FlatLabel>(page,
					state->status->text(), st::boxLabel));
			}
			if (const auto session = state->selectedSession.get()) {
				page->addRow(object_ptr<Ui::FlatLabel>(page,
					AutomaticSettingsSyncStatus(session), st::boxDividerLabel));
			}
		});
	}, u'?');

	const auto updateChat = [=] {
		const auto session = state->selectedSession.get();
		const auto available = SelectedAvailable(*state);
		chatButton->setDisabled(!available || Busy(*state));
		if (!session) {
			box->setContext(QString(), QString());
			chatButton->setValue(QString());
			return;
		}
		const auto magic = SyncMagicChatOf(session);
		const auto frame = magic
			? SyncMagicFrameOf(magic->last(), magic->binding())
			: SyncMagicFrame();
		const auto caption = SyncMagicChatCaption(session, frame);
		box->setContext(AccountLabel(session), caption);
		chatButton->setValue(caption.isEmpty() ? u"Choose chat"_q : caption);
		AcknowledgeSyncMagicProblem(session, frame);
	};
	const auto updateHistory = [=] {
		const auto session = state->selectedSession.get();
		const auto target = SelectedAvailable(*state)
			? AccountSyncInspectionTarget(session) : std::nullopt;
		history->setDisabled(!target.has_value());
		if (target) {
			const auto count = ListSyncConfigHistory(AccountSyncHistoryAccess(session, *target)).size();
			history->setValue(count == 1 ? u"1 local copy"_q
				: u"%1 local copies"_q.arg(qulonglong(count)));
		} else {
			history->setValue(QString());
		}
	};
	const auto updateAutomatic = [=] {
		const auto session = state->selectedSession.get();
		automatic->setDisabled(Busy(*state) || !SelectedAvailable(*state));
		automatic->setValue(session && AutomaticSettingsSyncEnabled(session)
			? tr::lng_settings_cloud_password_on(tr::now)
			: tr::lng_settings_cloud_password_off(tr::now));
		RefreshFirstUseStatus(*state);
	};
	state->refreshAuxiliary = [=] { updateAutomatic(); updateChat(); updateHistory(); };
	rpl::merge(
		AutomaticSettingsSyncChanges(),
		SettingsChanges(),
		SyncChatStatusChanges() | rpl::to_empty
	) | rpl::on_next([=] {
		crl::on_main(box, [=] {
			updateAutomatic();
			updateChat();
			updateHistory();
		});
	}, box->lifetime());
	history->setClickedCallback([=] {
		if (!SelectedAvailable(*state)) {
			return;
		}
		const auto origin = state->selectedSession;
		const auto target = AccountSyncInspectionTarget(origin.get());
		if (!target) { return; }
		box->pushPage(
			SyncConfigHistoryBox,
			AccountSyncHistoryAccess(state->selectedSession.get(), *target),
			HistoryReviewFor(box, state),
			crl::guard(box, [=](const SyncConfigHistoryEntry &entry, const AccountTransferReview &replacement) {
				const auto live = state->selectedSession.get();
				return origin && live == origin.get() && ValidateAccountSyncTarget(live, *target)
					&& RestoreFromHistory(box, state, entry, replacement);
			}),
			CaptureOwnListPreviewNotes(state->selectedSession.get()));
	});

	group->setChangedCallback([=](int value) {
		if (value < 0 || value >= int(state->choices.size())) {
			return;
		}
		ClearReview(*state);
		state->share.reset();
		const auto wasRunning = state->running;
		const auto wasPublishing = state->publishing;
		state->running = false;
		state->publishing = false;
		if (wasRunning && state->inventory) {
			state->inventory->Cancel();
		}
		if (wasPublishing && state->publisher) {
			state->publisher->Cancel();
		}
		const auto account = state->choices[value].account.get();
		const auto session = state->choices[value].session.get();
		if (!account || !session || account->maybeSession() != session) {
			StopForLostAccount(*state);
			return;
		}
		state->selectedIndex = value;
		state->selectedAccount = state->choices[value].account;
		state->selectedSession = state->choices[value].session;
		state->checkedAt = {};
		SetStatus(*state, QString());
	});
	SetStatus(*state, initial);
	if (state->selectedIndex < 0 && state->choices.size() > 1) {
		crl::on_main(box, [=] {
			if (state->selectedIndex < 0 && box->isVisible()) {
				chooseAccount();
			}
		});
	}
	if (state->explicitJoin && state->selectedSession.get() == preferred) {
		crl::on_main(box, [=] {
			if (state->selectedSession.get() == preferred && !Busy(*state)) {
				StartCheck(box, state, CheckFollowup::None);
			}
		});
	}

	for (const auto &choice : state->choices) {
		if (const auto account = choice.account.get()) {
			account->sessionChanges(
			) | rpl::on_next(crl::guard(box, [=](Main::Session *session) {
				if (account == state->selectedAccount.get()
					&& session != state->selectedSession.get()) {
					StopForLostAccount(*state);
				}
			}), box->lifetime());
		}
	}
	domain.accountsChanges(
	) | rpl::on_next(crl::guard(box, [=] {
		const auto account = state->selectedAccount.get();
		const auto session = state->selectedSession.get();
		if (state->selectedIndex >= 0
			&& (!account || !session || account->maybeSession() != session)) {
			StopForLostAccount(*state);
		}
	}), box->lifetime());
	box->boxClosing(
	) | rpl::on_next([=] {
		ClearReview(*state);
		state->share.reset();
		state->running = false;
		state->publishing = false;
		if (state->inventory) {
			state->inventory->Cancel();
		}
		if (state->publisher) {
			state->publisher->Cancel();
		}
	}, box->lifetime());
}

void SyncSetupBox(not_null<Ui::GenericBox*> box) {
	SyncPage::Show(box, [](not_null<SyncPage*> page) {
		BuildSyncSetupPage(page, nullptr, false);
	});
}

void SyncSetupBoxForAccount(not_null<Ui::GenericBox*> box, Main::Session *preferred) {
	SyncPage::Show(box, [=](not_null<SyncPage*> page) {
		BuildSyncSetupPage(page, preferred, preferred != nullptr);
	});
}

void SyncSetupBoxAtAccount(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> preferred) {
	SyncPage::Show(box, [=](not_null<SyncPage*> page) {
		BuildSyncSetupPage(page, preferred.get(), false);
	});
}

} // namespace Purple
