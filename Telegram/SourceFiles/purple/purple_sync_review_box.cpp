/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_sync_review_box.h"

#include "purple/purple_sync_panel.h"

#include "lang/lang_keys.h"
#include "purple/purple_config.h"
#include "purple/purple_settings_review_display.h"
#include "purple/purple_sync_config_text.h"
#include "purple/purple_sync_merge.h"
#include "ui/text/text_utilities.h"
#include "ui/vertical_list.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QStringList>

#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <memory>
#include <vector>

namespace Purple {
namespace {

using ChangePreview = Fn<void(const QByteArray&, const QByteArray&)>;

struct PreviewState {
	ConfigTextDiff diff;
	bool shown = false;
};

struct ReviewBoxState {
	SyncConfigReview review;
	Fn<void(std::optional<QString>, AccountTransferReview)> choose;
	AccountTransferReview replacement;
	std::vector<SyncConfigChoice> choices;
	Ui::FlatLabel *impact = nullptr;
	SyncRow *apply = nullptr;
	std::vector<std::optional<QString>> keys;
	rpl::variable<QString> confirmText;
	ChangePreview preview;
	Ui::FlatLabel *compare = nullptr;
	Ui::SlideWrap<Ui::FlatLabel> *newer = nullptr;
	Ui::SlideWrap<Ui::FlatLabel> *disclosure = nullptr;
	SyncRow *merge = nullptr;
	int selected = -1;
	bool done = false;
};

Ui::FlatLabel *AddLabel(
		not_null<Ui::VerticalLayout*> container,
		const QString &text,
		const style::FlatLabel &st = st::boxLabel) {
	return container->add(
		object_ptr<Ui::FlatLabel>(container, text, st),
		st::boxRowPadding);
}

[[nodiscard]] Ui::SlideWrap<Ui::FlatLabel> *AddHiddenLabel(
		not_null<Ui::VerticalLayout*> container,
		const QString &text,
		const style::FlatLabel &st) {
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			container,
			object_ptr<Ui::FlatLabel>(container, text, st)),
		st::boxRowPadding);
	wrap->hide(anim::type::instant);
	return wrap;
}

[[nodiscard]] ChangePreview AddChangePreview(
		not_null<SyncPage*> container,
		AccountListPreviewNotes listNotes) {
	const auto effects = container->add(object_ptr<Ui::VerticalLayout>(container));
	const auto summary = AddLabel(container, QString());
	const auto toggle = container->addButton(rpl::single(u"Show lines"_q), nullptr);
	const auto wrap = AddHiddenLabel(container, QString(), st::boxLabel);
	const auto lines = wrap->entity();
	lines->setSelectable(true);
	const auto state = container->lifetime().make_state<PreviewState>();
	const auto refreshLines = [=] {
		if (state->shown) {
			lines->setMarkedText(Ui::Text::Wrapped(
				tr::marked(SyncConfigDiffText(state->diff)),
				EntityType::Pre));
		}
	};
	toggle->setClickedCallback([=] {
		state->shown = !state->shown;
		toggle->setLabel(state->shown ? u"Hide lines"_q : u"Show lines"_q);
		refreshLines();
		wrap->toggle(state->shown, anim::type::instant);
	});
	return [=](const QByteArray &before, const QByteArray &after) {
		state->diff = DiffConfigText(before, after);
		const auto detail = SummarizeConfigChange(before, after);
		effects->clear();
		auto changes = std::vector<QString>();
		if (!detail.parsed || detail.entries.empty()) {
			changes = SyncConfigChangeLines(detail, state->diff);
		} else {
			const auto flattened = SettingsReviewDisplay::Flatten(detail);
			auto remaining = 0;
			auto shown = 0;
			for (const auto &[address, labels] : flattened) {
				for (const auto &[label, values] : labels) {
					for (const auto &value : values) {
						if (shown == kSyncConfigSummaryLimit) {
							++remaining;
							continue;
						}
						++shown;
						const auto heading = AddLabel(effects, QString());
						heading->setMarkedText(tr::bold(SettingsReviewDisplay::Heading(
							address, label, labels.size() > 1)));
						heading->setBreakEverywhere(true);
						const auto previous = AddLabel(effects, u"− "_q
							+ SettingsReviewDisplay::Value(value.before));
						const auto next = AddLabel(effects, u"+ "_q
							+ SettingsReviewDisplay::Value(value.after));
						previous->setBreakEverywhere(true);
						next->setBreakEverywhere(true);
						const auto colors = [=] {
							const auto ink = SettingsReviewDisplay::InkFor(st::boxBg->c);
							previous->setTextColorOverride(ink.removed);
							next->setTextColorOverride(ink.added);
						};
						colors();
						style::PaletteChanged() | rpl::on_next(colors, previous->lifetime());
					}
				}
			}
			if (remaining) {
				changes.push_back(u"and %1 more"_q.arg(remaining));
			}
		}
		if (listNotes) {
			const auto notes = listNotes(before, after);
			if (!notes.isEmpty()) { changes.push_back(notes); }
		}
		summary->setText(
			QStringList(changes.begin(), changes.end()).join(u'\n'));
		refreshLines();
	};
}

[[nodiscard]] const SyncConfigHeadRecord *OfferedRecord(
		const SyncConfigReview &review,
		const QString &key) {
	for (const auto &head : review.plan.offered) {
		if (head.key == key) {
			return FindSyncConfigHeadRecord(review, head);
		}
	}
	return nullptr;
}

void SelectReviewOption(not_null<ReviewBoxState*> state, int index) {
	const auto &review = state->review;
	const auto update = (review.plan.verdict == ConfigSyncVerdict::UpdateReady);
	state->selected = index;
	const auto key = state->keys[index];
	const auto record = key ? OfferedRecord(review, *key) : nullptr;
	if (state->merge) {
		state->merge->setShown(record && !record->newerSchema);
	}
	if (key) {
		state->compare->setText(update
			? u"Applying changes this device's settings like this:"_q
			: u"If you use this version, this device's settings change like "
				"this:"_q);
		state->preview(
			review.local.text,
			record ? record->text : QByteArray());
		state->newer->toggle(
			record && record->newerSchema,
			anim::type::instant);
	} else {
		const auto first = review.plan.offered.empty()
			? nullptr
			: FindSyncConfigHeadRecord(review, review.plan.offered.front());
		state->compare->setText(first
			? u"Your other devices will be offered this device's settings. "
				"Compared with %1's version:"_q.arg(SyncDeviceName(*first))
			: u"Your other devices will be offered this device's "
				"settings."_q);
		state->preview(first ? first->text : QByteArray(), review.local.text);
		state->newer->toggle(false, anim::type::instant);
	}
	const auto publishes = !update && SyncChoicePublishes(review, key);
	state->disclosure->entity()->setText(publishes
		? u"This choice also sends this device's settings to this account's "
			"sync chat. "_q + SyncCloudDisclosureText()
		: u"Joining links this device to this account's sync, so settings "
			"you publish from it later are sent to the sync chat. "_q
			+ SyncCloudDisclosureText());
	state->disclosure->toggle(
		publishes || !review.bound,
		anim::type::instant);
	auto impacts = QStringList();
	const auto &choice = state->choices[index];
	for (const auto &change : choice.impacts) {
		const auto source = change.replacedKey ? OfferedRecord(review, *change.replacedKey) : nullptr;
		impacts.push_back((source ? SyncDeviceName(*source) + u":\n"_q : QString())
			+ ConfigImpactDisplayText(change.impact));
	}
	if (state->replacement.usingGood) {
		impacts.push_back(tr::lng_purple_transfer_good(tr::now));
	}
	if (choice.dangerous && state->replacement.context.role == ConfigImpactFileRole::Global) {
		impacts.prepend(tr::lng_purple_transfer_global_warning(tr::now));
	}
	state->impact->setText(impacts.join(u"\n\n"_q));
	state->apply->setDisabled(!choice.impactReady);
	state->confirmText = SyncConfigChoiceButtonText(review, key);
}

void ConfirmSettingsMerge(
		not_null<SyncPage*> box,
		AccountTransferReview replacement,
		AccountListPreviewNotes listNotes,
		Fn<void(AccountTransferReview)> apply) {
	box->setTitle(rpl::single(u"Review merged settings"_q));
	box->setFooter(u"select"_q, u"cancel"_q);
	const auto container = box->verticalLayout();
	AddLabel(container, replacement.destination.file.path);
	AddLabel(container, u"Apply saves the merged file on this device. The original file, "
		"including its comments and formatting, is kept in Settings History."_q);
	if (replacement.impact.dangerous && replacement.context.role == ConfigImpactFileRole::Global) {
		AddLabel(container, tr::lng_purple_transfer_global_warning(tr::now));
	}
	AddLabel(container, ConfigImpactDisplayText(replacement.impact));
	AddChangePreview(box, std::move(listNotes))(
		replacement.context.current.text, replacement.impact.proposedText);
	const auto cancel = box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->addButton(rpl::single(u"Apply merge"_q), [=] {
		const auto done = apply;
		auto confirmed = replacement;
		box->closeBox();
		done(std::move(confirmed));
	});
	box->setFocusCallback([=] { cancel->setFocus(); });
}

void SettingsMergeBox(
		not_null<SyncPage*> box,
		SyncMergeReview review,
		QString device,
		AccountTransferReview replacement,
		AccountListPreviewNotes listNotes,
		Fn<void(AccountTransferReview)> apply) {
	using Choice = SyncMergeChoice;
	using Kind = SyncMergeDifference::Kind;
	box->setTitle(rpl::single(u"Merge settings with %1"_q.arg(device)));
	box->setFooter(u"select"_q, u"cancel"_q);
	const auto container = box->verticalLayout();
	AddLabel(container, u"Shared values are kept. Choose the values and list items to keep."_q);
	const auto choices = box->lifetime().make_state<std::vector<Choice>>(
		review.differences.size(), Choice::Unset);
	for (auto i = size_t(0); i != review.differences.size(); ++i) {
		const auto &row = review.differences[i];
		Ui::AddSkip(container);
		AddLabel(container, row.path);
		if (!row.local.isEmpty()) {
			AddLabel(container, u"This device\n%1"_q.arg(row.local))->setSelectable(true);
		}
		if (!row.remote.isEmpty()) {
			AddLabel(container, u"%1\n%2"_q.arg(device, row.remote))->setSelectable(true);
		}
		if (row.kind == Kind::Addition) {
			(*choices)[i] = Choice::Keep;
			const auto row = box->lifetime().make_state<SyncRow*>(nullptr);
			const auto keep = box->addButton(rpl::single(u"Keep this value"_q), [=] {
				auto &choice = (*choices)[i];
				choice = choice == Choice::Keep ? Choice::Drop : Choice::Keep;
				(*row)->setValue(choice == Choice::Keep ? u"On"_q : u"Off"_q);
			});
			*row = keep;
			keep->setValue(u"On"_q);
			continue;
		}
		const auto order = (row.kind == Kind::Order);
		const auto rows = box->lifetime().make_state<std::vector<std::pair<Choice, SyncRow*>>>();
		const auto add = [&](Choice value, const QString &label) {
			const auto option = box->addButton(rpl::single(label), [=] {
				(*choices)[i] = value;
				for (const auto &[key, button] : *rows) {
					button->setValue(key == value ? u"Selected"_q : QString());
				}
			});
			rows->emplace_back(value, option);
		};
		add(Choice::Local, order ? u"Use this device's order"_q : u"Use this device's value"_q);
		add(Choice::Remote, order ? u"Use %1's order"_q.arg(device) : u"Use %1's value"_q.arg(device));
		if (!order) {
			add(Choice::Drop, u"Drop this setting"_q);
		} else {
			(*choices)[i] = Choice::Local;
			rows->front().second->setValue(u"Selected"_q);
		}
	}
	const auto status = AddLabel(container, QString());
	box->addButton(rpl::single(u"Review merge"_q), [=] {
		if (ranges::contains(*choices, Choice::Unset)) {
			status->setText(u"Choose a value for each conflict before reviewing the merge."_q);
			return;
		}
		const auto text = BuildSyncMerge(review, *choices);
		if (!text || !SyncSettingsTextWritable(*text)) {
			status->setText(u"The merged settings file is too large or could not be generated."_q);
			return;
		}
		auto proposed = replacement;
		proposed.context.proposed = { *text, true };
		proposed.impact = AnalyzeConfigChange(proposed.context);
		if (proposed.impact.status != ConfigImpactStatus::Ready) {
			status->setText(tr::lng_purple_transfer_unavailable(tr::now));
			return;
		}
		box->pushPage(ConfirmSettingsMerge, std::move(proposed), listNotes,
			crl::guard(box, [=](AccountTransferReview confirmed) {
				const auto done = apply;
				box->closeBox();
				done(std::move(confirmed));
			}));
	});
	const auto cancel = box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->setFocusCallback([=] { cancel->setFocus(); });
}

} // namespace

void SyncConfigHistoryEntryBox(
		not_null<SyncPage*> box,
		SyncHistoryAccess access,
		SyncConfigHistoryEntry entry,
		SyncHistoryReview review,
		SyncHistoryRestore restore,
		Fn<void()> closeList,
		AccountListPreviewNotes listNotes,
		QString confirmText) {
	box->setTitle(rpl::single(u"Saved settings"_q));
	box->setFooter(u"select"_q, u"cancel"_q);
	const auto container = box->verticalLayout();
	AddLabel(container, SyncConfigHistoryRowText(entry));
	const auto text = entry.existed ? ReadSyncConfigHistory(access, entry.id) : std::nullopt;
	const auto replacement = text && review ? review(*text) : std::nullopt;
	const auto restorable = replacement && replacement->impact.status == ConfigImpactStatus::Ready;
	if (!entry.existed) {
		AddLabel(container, u"settings.toml did not exist when this entry was saved, so there is nothing to restore."_q);
	} else if (!restorable) {
		AddLabel(container, tr::lng_purple_transfer_unavailable(tr::now));
	} else {
		if (replacement->impact.dangerous && replacement->context.role == ConfigImpactFileRole::Global) {
			AddLabel(container, tr::lng_purple_transfer_global_warning(tr::now));
		}
		AddLabel(container, replacement->destination.file.path);
		AddLabel(container, ConfigImpactDisplayText(replacement->impact));
		if (replacement->usingGood) {
			AddLabel(container, tr::lng_purple_transfer_good(tr::now));
		}
		const auto preview = AddChangePreview(box, listNotes);
		preview(replacement->context.current.text, *text);
		box->addButton(rpl::single(confirmText), [=] {
			if (access.valid && access.valid() && restore && restore(entry, *replacement)) {
				box->closeBox();
				if (closeList) { closeList(); }
			}
		});
	}
	const auto cancel = box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->setFocusCallback([=] { cancel->setFocus(); });
}

void SyncConfigReviewBox(
		not_null<SyncPage*> box,
		SyncConfigReviewBoxArgs args) {
	const auto state = box->lifetime().make_state<ReviewBoxState>();
	state->review = std::move(args.review);
	state->choose = std::move(args.choose);
	state->replacement = std::move(args.replacement);
	const auto &review = state->review;
	const auto update = (review.plan.verdict == ConfigSyncVerdict::UpdateReady);
	const auto first = review.plan.offered.empty()
		? nullptr
		: FindSyncConfigHeadRecord(review, review.plan.offered.front());
	box->setTitle(rpl::single(update
		? u"Review incoming settings"_q
		: review.bound
		? u"Choose settings"_q
		: u"Join sync"_q));
	const auto container = box->verticalLayout();
	box->setFooter(u"select"_q, u"cancel"_q);
	if (update && first) {
		AddLabel(container, u"%1 · changed %2"_q.arg(
			SyncDeviceName(*first), SyncRecordTimeText(first->at)), st::boxDividerLabel);
	}
	AddLabel(container, state->replacement.context.role == ConfigImpactFileRole::Global
		? tr::lng_purple_transfer_global_role(tr::now) : tr::lng_purple_transfer_own_role(tr::now));
	AddLabel(container, state->replacement.destination.file.path);
	AddLabel(container, SyncConfigChoiceIntro(review));
	Ui::AddSkip(container);

	auto labels = std::vector<QString>();
	state->choices = SyncConfigChoices(
		review,
		SyncSettingsPublishable(review),
		state->replacement.context);
	const auto &choices = state->choices;
	for (const auto &choice : choices) {
		state->keys.push_back(choice.key);
		if (choice.key) {
			const auto &record = review.heads[choice.head];
			labels.push_back(u"%1 · changed %2"_q.arg(
				SyncDeviceName(record),
				SyncRecordTimeText(record.at)));
		} else {
			labels.push_back(u"This device's settings"_q);
		}
	}
	if (state->keys.empty()) {
		AddLabel(container, u"Nothing can be chosen from this check. Check "
			"again."_q);
		return;
	}
	const auto rows = box->lifetime().make_state<std::vector<SyncRow*>>();
	for (auto i = 0; i != int(labels.size()); ++i) {
		rows->push_back(box->addButton(rpl::single(labels[i]), [=] {
			for (auto j = 0; j != int(rows->size()); ++j) {
				(*rows)[j]->setValue(j == i ? u"Selected"_q : QString());
			}
			SelectReviewOption(state, i);
		}));
	}
	Ui::AddSkip(container);
	state->compare = AddLabel(container, QString());
	state->preview = AddChangePreview(box, args.listNotes);
	if (!update && args.merge && review.local.status == SyncSettingsFileStatus::Present
		&& !review.local.usingLastGood) {
		state->merge = box->addButton(rpl::single(u"Merge with this device"_q), [=, merge = std::move(args.merge), listNotes = std::move(args.listNotes)] {
			if (state->selected < 0 || state->done) {
				return;
			}
			const auto key = state->keys[state->selected];
			const auto record = key ? OfferedRecord(state->review, *key) : nullptr;
			const auto mergeReview = record && !record->newerSchema
				? ReviewSyncMerge(state->review.local.text, record->text)
				: std::nullopt;
			if (!mergeReview) {
				state->compare->setText(u"These settings have no mergeable differences, "
					"use different schemas, or have too many differences to review."_q);
				return;
			}
			box->pushPage(SettingsMergeBox, *mergeReview,
				SyncDeviceName(*record), state->replacement, listNotes,
				crl::guard(box, [=](AccountTransferReview confirmed) {
					const auto done = merge;
					const auto source = *key;
					state->done = true;
					box->closeBox();
					done(source, std::move(confirmed));
				}));
		});
		state->merge->setShown(false);
	}
	state->newer = AddHiddenLabel(
		container,
		u"Made with a newer Purple. Settings this version does not know "
			"may be ignored here."_q,
		st::boxDividerLabel);
	state->disclosure = AddHiddenLabel(
		container,
		QString(),
		st::boxDividerLabel);
	state->impact = AddLabel(container, QString());

	state->confirmText = u"Apply"_q;
	state->apply = box->addButton(state->confirmText.value(), [=] {
		if (state->done || state->selected < 0 || !state->choices[state->selected].impactReady) {
			return;
		}
		state->done = true;
		const auto choose = state->choose;
		const auto key = state->keys[state->selected];
		if (choose) {
			auto replacement = state->replacement;
			const auto record = key ? OfferedRecord(state->review, *key) : nullptr;
			replacement.context.proposed = { record ? record->text : state->review.local.text, true };
			replacement.impact = AnalyzeConfigChange(replacement.context);
			box->closeBox();
			choose(key, std::move(replacement));
		}
	});
	state->apply->setDisabled(true);
	const auto cancel = box->addButton(
		rpl::single(update ? u"Not now"_q : u"Cancel"_q),
		[=] { box->closeBox(); });
	box->setFocusCallback([=] { cancel->setFocus(); });
	if (update && rows->size() == 1) {
		rows->front()->clicked(Qt::NoModifier, Qt::LeftButton);
	}
}

void SyncConfigHistoryBox(
		not_null<SyncPage*> box,
		SyncHistoryAccess access,
		SyncHistoryReview review,
		SyncHistoryRestore restore,
		AccountListPreviewNotes listNotes) {
	box->setTitle(rpl::single(u"Settings history"_q));
	box->setFooter(u"preview"_q, u"back"_q);
	AddLabel(box, u"Open a saved copy to preview what restoring it would change."_q,
		st::boxDividerLabel);
	const auto entries = ListSyncConfigHistory(access);
	if (entries.empty()) {
		AddLabel(box, u"No copies yet."_q, st::boxDividerLabel);
	}
	const auto closeList = crl::guard(box, [=] { box->closeBox(); });
	for (const auto &entry : entries) {
		const auto detail = SyncConfigHistoryRowText(entry);
		const auto title = SyncConfigHistoryMomentText(entry);
		const auto subtitle = detail.mid(title.size() + QStringView(u" · ").size());
		box->addButton(rpl::single(title), [=] {
			box->pushPage(
				SyncConfigHistoryEntryBox,
				access,
				entry,
				review,
				restore,
				closeList,
				listNotes,
				u"Restore"_q);
		}, {}, subtitle);
	}
}

} // namespace Purple
