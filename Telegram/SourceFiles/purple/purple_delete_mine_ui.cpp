#include "purple/purple_delete_mine.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "purple/purple_config.h"
#include "purple/purple_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/format_values.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_purple_delete_mine.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QApplication>

#include <map>

namespace Purple {
namespace {

constexpr auto kPresets = std::array{
	DeleteMinePreset::All,
	DeleteMinePreset::Day,
	DeleteMinePreset::Week,
	DeleteMinePreset::Month,
	DeleteMinePreset::Custom,
};
constexpr auto kPresetKeys = std::array{
	Qt::Key_A, Qt::Key_H, Qt::Key_W, Qt::Key_M, Qt::Key_C,
};

[[nodiscard]] QString PresetLabel(DeleteMinePreset preset) {
	switch (preset) {
	case DeleteMinePreset::All: return tr::lng_purple_delete_mine_all(tr::now);
	case DeleteMinePreset::Day: return tr::lng_purple_delete_mine_day(tr::now);
	case DeleteMinePreset::Week: return tr::lng_purple_delete_mine_week(tr::now);
	case DeleteMinePreset::Month: return tr::lng_purple_delete_mine_month(tr::now);
	case DeleteMinePreset::Custom: return tr::lng_purple_delete_mine_custom(tr::now);
	}
	Unexpected("Delete Mine range.");
}

constexpr auto kLastRulesPref = "purple_delete_mine_rules";

constexpr auto kKinds = std::array{
	DeleteMineKind::Text, DeleteMineKind::Photo, DeleteMineKind::Video,
	DeleteMineKind::Round, DeleteMineKind::Voice, DeleteMineKind::Music,
	DeleteMineKind::File, DeleteMineKind::Gif, DeleteMineKind::Sticker,
	DeleteMineKind::Poll, DeleteMineKind::Location, DeleteMineKind::Contact,
	DeleteMineKind::Link,
};
constexpr auto kKindKeys = std::array{
	Qt::Key_T, Qt::Key_P, Qt::Key_V, Qt::Key_B, Qt::Key_I, Qt::Key_M,
	Qt::Key_F, Qt::Key_G, Qt::Key_S, Qt::Key_L, Qt::Key_O, Qt::Key_C, Qt::Key_U,
};
constexpr auto kOrigins = std::array{
	DeleteMineOrigin::Written, DeleteMineOrigin::Channel,
	DeleteMineOrigin::Person, DeleteMineOrigin::Group,
};
constexpr auto kOriginKeys = std::array{
	Qt::Key_M, Qt::Key_C, Qt::Key_U, Qt::Key_G,
};

[[nodiscard]] QString KindLabel(std::optional<DeleteMineKind> kind) {
	if (!kind) {
		return tr::lng_purple_delete_mine_kind_other(tr::now);
	}
	switch (*kind) {
	case DeleteMineKind::Text: return tr::lng_purple_delete_mine_kind_text(tr::now);
	case DeleteMineKind::Photo: return tr::lng_purple_delete_mine_kind_photo(tr::now);
	case DeleteMineKind::Video: return tr::lng_purple_delete_mine_kind_video(tr::now);
	case DeleteMineKind::Round: return tr::lng_purple_delete_mine_kind_round(tr::now);
	case DeleteMineKind::Voice: return tr::lng_purple_delete_mine_kind_voice(tr::now);
	case DeleteMineKind::Music: return tr::lng_purple_delete_mine_kind_music(tr::now);
	case DeleteMineKind::File: return tr::lng_purple_delete_mine_kind_file(tr::now);
	case DeleteMineKind::Gif: return tr::lng_purple_delete_mine_kind_gif(tr::now);
	case DeleteMineKind::Sticker: return tr::lng_purple_delete_mine_kind_sticker(tr::now);
	case DeleteMineKind::Poll: return tr::lng_purple_delete_mine_kind_poll(tr::now);
	case DeleteMineKind::Location: return tr::lng_purple_delete_mine_kind_location(tr::now);
	case DeleteMineKind::Contact: return tr::lng_purple_delete_mine_kind_contact(tr::now);
	case DeleteMineKind::Link: return tr::lng_purple_delete_mine_kind_link(tr::now);
	}
	Unexpected("Delete Mine content.");
}

[[nodiscard]] QString OriginLabel(DeleteMineOrigin origin) {
	switch (origin) {
	case DeleteMineOrigin::Written: return tr::lng_purple_delete_mine_origin_written(tr::now);
	case DeleteMineOrigin::Channel: return tr::lng_purple_delete_mine_origin_channel(tr::now);
	case DeleteMineOrigin::Person: return tr::lng_purple_delete_mine_origin_person(tr::now);
	case DeleteMineOrigin::Group: return tr::lng_purple_delete_mine_origin_group(tr::now);
	case DeleteMineOrigin::Unknown: return tr::lng_purple_delete_mine_origin_unknown(tr::now);
	}
	Unexpected("Delete Mine origin.");
}

[[nodiscard]] QString CaptionLabel(DeleteMineCaption caption) {
	switch (caption) {
	case DeleteMineCaption::Any: return tr::lng_purple_delete_mine_caption_any(tr::now);
	case DeleteMineCaption::With: return tr::lng_purple_delete_mine_caption_with(tr::now);
	case DeleteMineCaption::Without: return tr::lng_purple_delete_mine_caption_without(tr::now);
	}
	Unexpected("Delete Mine caption.");
}

[[nodiscard]] QString RepliesLabel(DeleteMineReplies replies) {
	switch (replies) {
	case DeleteMineReplies::Any: return tr::lng_purple_delete_mine_any(tr::now);
	case DeleteMineReplies::OnlyReplies:
		return tr::lng_purple_delete_mine_only_replies(tr::now);
	case DeleteMineReplies::OnlyNonReplies:
		return tr::lng_purple_delete_mine_only_non_replies(tr::now);
	}
	Unexpected("Delete Mine replies.");
}

[[nodiscard]] QString RuleValue(QString label, const QString &value) {
	return label + u"   ·   "_q + value;
}

[[nodiscard]] QString CheckedChoice(QString label, bool checked) {
	return (checked ? u"☑  "_q : u"☐  "_q) + label;
}

[[nodiscard]] QString ExampleLabel(const DeleteMineExample &entry) {
	const auto date = QDateTime::fromSecsSinceEpoch(entry.date);
	const auto timestamp = QLocale().toString(date, QLocale::ShortFormat);
	const auto icon = [&] {
		if (entry.album) {
			return u"▤"_q;
		}
		switch (entry.kind.value_or(DeleteMineKind::File)) {
		case DeleteMineKind::Photo: return u"▧"_q;
		case DeleteMineKind::Video:
		case DeleteMineKind::Round: return u"▶"_q;
		case DeleteMineKind::Voice:
		case DeleteMineKind::Music: return u"♫"_q;
		case DeleteMineKind::Link: return u"↗"_q;
		case DeleteMineKind::Text: return u"≡"_q;
		default: return u"◇"_q;
		}
	}();
	const auto snippet = [&] {
		if (!entry.text.isEmpty()) {
			return entry.text;
		} else if (entry.kind == DeleteMineKind::Photo) {
			return tr::lng_purple_delete_mine_example_photo(tr::now);
		} else if (entry.kind == DeleteMineKind::Voice && entry.duration > 0) {
			return tr::lng_purple_delete_mine_example_voice(
				tr::now, lt_time, Ui::FormatDurationText(entry.duration));
		}
		return KindLabel(entry.kind);
	}();
	const auto source = [&] {
		if (entry.origin == DeleteMineOrigin::Written) {
			return QString();
		} else if (entry.source.isEmpty()) {
			return OriginLabel(entry.origin);
		}
		switch (entry.origin) {
		case DeleteMineOrigin::Channel:
			return tr::lng_purple_delete_mine_example_channel(
				tr::now, lt_name, entry.source);
		case DeleteMineOrigin::Group:
			return tr::lng_purple_delete_mine_example_group(
				tr::now, lt_name, entry.source);
		default:
			return tr::lng_purple_delete_mine_example_source(
				tr::now, lt_name, entry.source);
		}
	}();
	return timestamp + u"  "_q + icon + u"  "_q
		+ (source.isEmpty() ? snippet : source + u"  ·  "_q + snippet);
}

struct Selection {
	DeleteMineRules rules;
	int preset = 0;
	QString from;
	QString through;
};

[[nodiscard]] Selection ReadSelection() {
	const auto bytes = Core::App().settings().readPref<QByteArray>(kLastRulesPref);
	const auto saved = QJsonDocument::fromJson(bytes).object();
	constexpr auto kContents = DeleteMineBit(DeleteMineKind::Link) * 2 - 1;
	constexpr auto kOrigins = DeleteMineBit(DeleteMineOrigin::Unknown) - 1;
	return {
		.rules = {
			.content = std::uint32_t(saved.value(u"content"_q).toInt()) & kContents,
			.origin = std::uint32_t(saved.value(u"origin"_q).toInt()) & kOrigins,
			.caption = DeleteMineCaption(std::clamp(saved.value(u"caption"_q).toInt(), 0, 2)),
			.replies = DeleteMineReplies(std::clamp(saved.value(u"replies"_q).toInt(), 0, 2)),
			.keepPinned = saved.value(u"keepPinned"_q).toBool(true),
		},
		.preset = std::clamp(saved.value(u"preset"_q).toInt(), 0, int(kPresets.size()) - 1),
		.from = saved.value(u"from"_q).toString(),
		.through = saved.value(u"through"_q).toString(),
	};
}

void SaveSelection(const Selection &selection) {
	const auto &rules = selection.rules;
	const auto saved = QJsonObject{
		{ u"content"_q, int(rules.content) },
		{ u"origin"_q, int(rules.origin) },
		{ u"caption"_q, int(rules.caption) },
		{ u"replies"_q, int(rules.replies) },
		{ u"keepPinned"_q, rules.keepPinned },
		{ u"preset"_q, selection.preset },
		{ u"from"_q, selection.from },
		{ u"through"_q, selection.through },
	};
	Core::App().settings().writePref<QByteArray>(
		kLastRulesPref, QJsonDocument(saved).toJson(QJsonDocument::Compact));
	Core::App().saveSettingsDelayed();
}

struct PausedPreview {
	DeleteMineRequest request;
	Selection selection;
	DeleteMineScan scan;
};

std::map<Window::SessionController*, std::optional<PausedPreview>> PausedPreviews;

void RememberPreview(
		not_null<Window::SessionController*> controller,
		PausedPreview preview) {
	const auto [entry, created] = PausedPreviews.try_emplace(controller);
	if (created) {
		controller->lifetime().add([=] { PausedPreviews.erase(controller); });
	}
	entry->second = std::move(preview);
}

[[nodiscard]] std::optional<PausedPreview> ResumePreview(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		int topicRoot) {
	const auto entry = PausedPreviews.find(controller);
	if (entry != end(PausedPreviews) && entry->second
		&& entry->second->request.peer == peer
		&& entry->second->request.topicRoot == topicRoot) {
		return base::take(entry->second);
	}
	return std::nullopt;
}

class DeleteMineChoiceButton final : public Ui::SettingsButton {
public:
	using SettingsButton::SettingsButton;

protected:
	void focusInEvent(QFocusEvent *event) override {
		SettingsButton::focusInEvent(event);
		update();
	}

	void focusOutEvent(QFocusEvent *event) override {
		SettingsButton::focusOutEvent(event);
		update();
	}

	void paintEvent(QPaintEvent *event) override {
		if (!hasFocus()) {
			SettingsButton::paintEvent(event);
			return;
		}
		auto p = Painter(this);
		paintBg(p, event->rect(), true);
		p.fillRect(style::rtlrect(0, 0, st::purpleDeleteMineRuleFocusLine,
			height(), width()), st::windowActiveTextFg);
		paintText(p, true, width());
	}
};

class DeleteMineBox final : public QObject {
public:
	DeleteMineBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		int topicRoot);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

private:
	enum class Page { Rules, Range, Custom, Content, Origin, Replies, Examples, Confirm };

	struct Choice {
		not_null<Ui::SettingsButton*> button;
		Qt::Key key;
		Fn<void()> run;
	};

	void setup(Page page, int cursor = 0);
	void showRules(int cursor = 0);
	void showRange();
	void showCustom();
	void showContent(int cursor = 0);
	void showOrigins(int cursor = 0);
	void showReplies();
	void chooseRange(int index);
	void chooseDates();
	void changed();
	void startScan(bool examples);
	void showExamples();
	void updateExamples(const DeleteMineScan &scan, bool finished);
	void showConfirm();
	void jumpTo(const DeleteMineExample &entry);
	void confirm();
	void back();
	void focus();
	void select(int cursor);
	void activate(int index);
	Ui::FlatLabel *label(QString text, const style::FlatLabel &st = st::boxLabel);
	void choice(QString text, Qt::Key key, Fn<void()> run);
	void setReviewButton();
	[[nodiscard]] QString contentSummary() const;
	[[nodiscard]] QString originSummary() const;
	[[nodiscard]] QString rangeSummary() const;
	[[nodiscard]] QString summary() const;
	[[nodiscard]] QString emptyMessage() const;
	[[nodiscard]] std::optional<DeleteMineRange> range() const;
	[[nodiscard]] bool keyPress(const QKeyEvent &event);

	const not_null<Ui::GenericBox*> _box;
	const base::weak_ptr<Window::SessionController> _controller;
	const not_null<PeerData*> _peer;
	const int _topicRoot;
	const not_null<Ui::VerticalLayout*> _rows;
	std::vector<Choice> _choices;
	QPointer<Ui::InputField> _from;
	QPointer<Ui::InputField> _through;
	QPointer<Ui::Checkbox> _reactions;
	QPointer<Ui::RoundButton> _confirm;
	QPointer<Ui::AbstractButton> _back;
	QPointer<Ui::FlatLabel> _exampleHeader;
	std::unique_ptr<QObject> _countScope;
	std::optional<DeleteMineRequest> _request;
	DeleteMineScan _scan;
	Selection _selection;
	Page _page = Page::Rules;
	int _cursor = 0;
	int _rendered = 0;
	bool _complete = false;
	bool _fromExamples = false;
	bool _queue = false;
	bool _closing = false;
};

DeleteMineBox::DeleteMineBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		int topicRoot)
: QObject(box)
, _box(box)
, _controller(base::make_weak(controller))
, _peer(peer)
, _topicRoot(topicRoot)
, _rows(box->addRow(object_ptr<Ui::VerticalLayout>(box)))
, _selection(ReadSelection()) {
	_box->setTitle(tr::lng_purple_delete_mine_title());
	_box->setWidth(st::purpleDeleteMineRulesWidth);
	_box->setMaxHeight(st::purpleDeleteMineRulesHeight);
	_box->setCloseByEscape(false);
	_box->setFocusCallback([=] { focus(); });
	_rows->setFocusPolicy(Qt::StrongFocus);
	qApp->installEventFilter(this);
	if (auto resumed = ResumePreview(controller, peer, topicRoot)) {
		_selection = std::move(resumed->selection);
		_request = resumed->request;
		_scan = std::move(resumed->scan);
		_fromExamples = _complete = true;
		showExamples();
		updateExamples(_scan, true);
	} else {
		showRules();
	}
}

void DeleteMineBox::setup(Page page, int cursor) {
	_countScope.reset();
	_page = page;
	_cursor = cursor;
	_rendered = 0;
	_choices.clear();
	_rows->clear();
	_box->clearButtons();
	_confirm = nullptr;
	_back = _box->addLeftButton(
		page == Page::Rules ? tr::lng_cancel() : tr::lng_purple_delete_mine_back(),
		[=] { crl::on_main(this, [=] { back(); }); });
	_back->setFocusPolicy(Qt::StrongFocus);
}

Ui::FlatLabel *DeleteMineBox::label(QString text, const style::FlatLabel &st) {
	return _rows->add(object_ptr<Ui::FlatLabel>(_rows, std::move(text), st));
}

void DeleteMineBox::choice(QString text, Qt::Key key, Fn<void()> run) {
	if (key != Qt::Key_unknown) {
		text = u"%1  ·  %2"_q.arg(QChar(ushort(key)).toLower()).arg(text);
	}
	const auto index = int(_choices.size());
	const auto button = _rows->add(object_ptr<DeleteMineChoiceButton>(
		_rows, rpl::single(std::move(text))));
	button->setFocusPolicy(Qt::StrongFocus);
	button->setClickedCallback([=] { activate(index); });
	_choices.push_back({ button, key, std::move(run) });
}

void DeleteMineBox::select(int cursor) {
	if (_choices.empty()) {
		return;
	}
	_cursor = std::clamp(cursor, 0, int(_choices.size()) - 1);
	const auto button = _choices[_cursor].button;
	button->setFocus();
	_box->scrollToWidget(button);
}

void DeleteMineBox::activate(int index) {
	crl::on_main(this, [=] {
		if (!_closing && index >= 0 && index < int(_choices.size())) {
			_cursor = index;
			const auto run = _choices[index].run;
			run();
		}
	});
}

QString DeleteMineBox::contentSummary() const {
	auto selected = QStringList();
	for (const auto kind : kKinds) {
		if (_selection.rules.content & DeleteMineBit(kind)) {
			selected.push_back(KindLabel(kind));
		}
	}
	const auto caption = _selection.rules.caption;
	if (selected.isEmpty()) {
		return (caption == DeleteMineCaption::Any)
			? tr::lng_purple_delete_mine_any(tr::now)
			: CaptionLabel(caption);
	}
	auto summary = selected.join(u", "_q);
	if (caption != DeleteMineCaption::Any) {
		summary += u"  ·  "_q;
		summary += (caption == DeleteMineCaption::With)
			? tr::lng_purple_delete_mine_with_captions(tr::now)
			: tr::lng_purple_delete_mine_without_captions(tr::now);
	}
	return summary;
}

QString DeleteMineBox::originSummary() const {
	auto selected = QStringList();
	for (const auto origin : kOrigins) {
		if (_selection.rules.origin & DeleteMineBit(origin)) {
			selected.push_back(OriginLabel(origin));
		}
	}
	return selected.isEmpty() ? tr::lng_purple_delete_mine_any(tr::now)
		: selected.join(u", "_q);
}

QString DeleteMineBox::rangeSummary() const {
	return (kPresets[_selection.preset] == DeleteMinePreset::Custom
			&& !_selection.from.isEmpty() && !_selection.through.isEmpty())
		? u"%1  ·  %2"_q.arg(_selection.from, _selection.through)
		: PresetLabel(kPresets[_selection.preset]);
}

QString DeleteMineBox::summary() const {
	const auto &rules = _selection.rules;
	auto active = QStringList();
	if (rules.content || rules.caption != DeleteMineCaption::Any) {
		active.push_back(contentSummary());
	}
	if (rules.origin) {
		active.push_back(originSummary());
	}
	if (kPresets[_selection.preset] != DeleteMinePreset::All) {
		active.push_back(rangeSummary());
	}
	if (rules.replies != DeleteMineReplies::Any) {
		active.push_back(RepliesLabel(rules.replies));
	}
	if (rules.keepPinned) {
		active.push_back(tr::lng_purple_delete_mine_pinned_kept(tr::now));
	}
	return active.isEmpty()
		? tr::lng_purple_delete_mine_all_messages(tr::now)
		: active.join(u" · "_q);
}

QString DeleteMineBox::emptyMessage() const {
	return (kPresets[_selection.preset] == DeleteMinePreset::All)
		? tr::lng_purple_delete_mine_empty(tr::now)
		: tr::lng_purple_delete_mine_no_matches(tr::now);
}

std::optional<DeleteMineRange> DeleteMineBox::range() const {
	const auto preset = kPresets[_selection.preset];
	return (preset == DeleteMinePreset::Custom)
		? DeleteMineCustomRange(
			QDate::fromString(_selection.from, Qt::ISODate),
			QDate::fromString(_selection.through, Qt::ISODate),
			QTimeZone::systemTimeZone())
		: DeleteMinePresetRange(preset, QDateTime::currentSecsSinceEpoch());
}

void DeleteMineBox::changed() {
	_request.reset();
	_scan = {};
	_complete = false;
	SaveSelection(_selection);
}

void DeleteMineBox::showRules(int cursor) {
	setup(Page::Rules, cursor);
	label(summary());
	if (_topicRoot) {
		label(tr::lng_purple_delete_mine_topic_scope(tr::now), st::boxDividerLabel);
	}
	choice(RuleValue(tr::lng_purple_delete_mine_when(tr::now), rangeSummary()),
		Qt::Key_W, [=] { showRange(); });
	choice(RuleValue(tr::lng_purple_delete_mine_content(tr::now), contentSummary()),
		Qt::Key_M, [=] { showContent(); });
	choice(RuleValue(tr::lng_purple_delete_mine_origin(tr::now), originSummary()),
		Qt::Key_O, [=] { showOrigins(); });
	choice(RuleValue(tr::lng_purple_delete_mine_replies(tr::now),
		RepliesLabel(_selection.rules.replies)), Qt::Key_R, [=] { showReplies(); });
	choice(CheckedChoice(tr::lng_purple_delete_mine_keep_pinned(tr::now),
		_selection.rules.keepPinned), Qt::Key_P, [=] {
		_selection.rules.keepPinned = !_selection.rules.keepPinned;
		changed();
		showRules(4);
	});
	label(tr::lng_purple_delete_mine_rules_keys(tr::now), st::boxDividerLabel);
	_box->addButton(tr::lng_purple_delete_mine_preview_matches(), [=] {
		crl::on_main(this, [=] { startScan(true); });
	})->setFocusPolicy(Qt::StrongFocus);
	_box->addButton(tr::lng_purple_delete_mine_review(), [=] {
		crl::on_main(this, [=] { startScan(false); });
	})->setFocusPolicy(Qt::StrongFocus);
	focus();
}

void DeleteMineBox::showRange() {
	setup(Page::Range, _selection.preset);
	for (auto i = 0; i != int(kPresets.size()); ++i) {
		choice(CheckedChoice(PresetLabel(kPresets[i]), i == _selection.preset),
			kPresetKeys[i], [=] { chooseRange(i); });
	}
	label(tr::lng_purple_delete_mine_range_keys(tr::now), st::boxDividerLabel);
	focus();
}

void DeleteMineBox::showContent(int cursor) {
	setup(Page::Content, cursor);
	label(tr::lng_purple_delete_mine_filter_keys(tr::now), st::boxDividerLabel);
	choice(CheckedChoice(tr::lng_purple_delete_mine_any(tr::now),
		_selection.rules.content == 0), Qt::Key_A, [=] {
		_selection.rules.content = 0;
		changed();
		showContent();
	});
	for (auto i = 0; i != int(kKinds.size()); ++i) {
		const auto bit = DeleteMineBit(kKinds[i]);
		choice(CheckedChoice(KindLabel(kKinds[i]), _selection.rules.content & bit),
			kKindKeys[i], [=] {
			_selection.rules.content ^= bit;
			changed();
			showContent(i + 1);
		});
	}
	constexpr auto captions = std::array{
		DeleteMineCaption::Any, DeleteMineCaption::With, DeleteMineCaption::Without,
	};
	constexpr auto keys = std::array{ Qt::Key_N, Qt::Key_X, Qt::Key_Z };
	for (auto i = 0; i != int(captions.size()); ++i) {
		const auto caption = captions[i];
		choice(CheckedChoice(CaptionLabel(caption), _selection.rules.caption == caption),
			keys[i], [=] {
			_selection.rules.caption = caption;
			changed();
			showContent(int(kKinds.size()) + i + 1);
		});
	}
	focus();
}

void DeleteMineBox::showOrigins(int cursor) {
	setup(Page::Origin, cursor);
	choice(CheckedChoice(tr::lng_purple_delete_mine_any(tr::now),
		_selection.rules.origin == 0), Qt::Key_A, [=] {
		_selection.rules.origin = 0;
		changed();
		showOrigins();
	});
	for (auto i = 0; i != int(kOrigins.size()); ++i) {
		const auto bit = DeleteMineBit(kOrigins[i]);
		choice(CheckedChoice(OriginLabel(kOrigins[i]), _selection.rules.origin & bit),
			kOriginKeys[i], [=] {
			_selection.rules.origin ^= bit;
			changed();
			showOrigins(i + 1);
		});
	}
	label(tr::lng_purple_delete_mine_filter_keys(tr::now), st::boxDividerLabel);
	focus();
}

void DeleteMineBox::showReplies() {
	setup(Page::Replies, int(_selection.rules.replies));
	constexpr auto replies = std::array{
		DeleteMineReplies::Any, DeleteMineReplies::OnlyReplies,
		DeleteMineReplies::OnlyNonReplies,
	};
	constexpr auto keys = std::array{ Qt::Key_A, Qt::Key_R, Qt::Key_N };
	for (auto i = 0; i != int(replies.size()); ++i) {
		const auto value = replies[i];
		choice(CheckedChoice(RepliesLabel(value), _selection.rules.replies == value),
			keys[i], [=] {
			_selection.rules.replies = value;
			changed();
			showRules(3);
		});
	}
	focus();
}

void DeleteMineBox::showCustom() {
	setup(Page::Custom);
	label(tr::lng_purple_delete_mine_custom_help(tr::now));
	_from = _rows->add(object_ptr<Ui::InputField>(
		_rows, st::defaultInputField, tr::lng_purple_delete_mine_from(), _selection.from));
	_through = _rows->add(object_ptr<Ui::InputField>(
		_rows, st::defaultInputField, tr::lng_purple_delete_mine_through(), _selection.through));
	_from->setAccessibleName(tr::lng_purple_delete_mine_from(tr::now));
	_through->setAccessibleName(tr::lng_purple_delete_mine_through(tr::now));
	_from->setMaxLength(10);
	_through->setMaxLength(10);
	QWidget::setTabOrder(_from, _through);
	_confirm = _box->addButton(tr::lng_continue(), [=] {
		crl::on_main(this, [=] { chooseDates(); });
	});
	_confirm->setFocusPolicy(Qt::StrongFocus);
	focus();
}

void DeleteMineBox::chooseRange(int index) {
	if (kPresets[index] == DeleteMinePreset::Custom) {
		showCustom();
		return;
	}
	_selection.preset = index;
	changed();
	showRules();
}

void DeleteMineBox::chooseDates() {
	const auto fromText = _from->getLastText().trimmed();
	const auto throughText = _through->getLastText().trimmed();
	const auto from = QDate::fromString(fromText, Qt::ISODate);
	const auto through = QDate::fromString(throughText, Qt::ISODate);
	if (!from.isValid() || from.toString(Qt::ISODate) != fromText) {
		_from->showError();
	} else if (!through.isValid() || through.toString(Qt::ISODate) != throughText
		|| !DeleteMineCustomRange(from, through, QTimeZone::systemTimeZone())) {
		_through->showError();
	} else {
		_selection.preset = int(DeleteMinePreset::Custom);
		_selection.from = fromText;
		_selection.through = throughText;
		changed();
		showRules();
	}
}

void DeleteMineBox::startScan(bool examples) {
	const auto selected = range();
	if (!selected) {
		showCustom();
		return;
	}
	_scan = {};
	_complete = false;
	_fromExamples = examples;
	_request = DeleteMineRequest{
		.peer = _peer,
		.range = *selected,
		.rules = _selection.rules,
		.topicRoot = _topicRoot,
	};
	_request->path = DeleteMineMethod(*_request);
	if (examples) {
		showExamples();
	} else {
		setup(Page::Confirm);
		label(tr::lng_purple_delete_mine_counting(tr::now));
		focus();
	}
	_countScope = std::make_unique<QObject>();
	PreviewDeleteMine(_countScope.get(), *_request, examples, [=](
			const DeleteMineScan &scan,
			bool finished) {
		_scan = scan;
		_complete = finished;
		if (finished) {
			_request->count = scan.count;
			_request->newestId = scan.newestId;
			_request->localFilter = scan.localFilter;
		}
		if (examples) {
			updateExamples(scan, finished);
		} else if (finished) {
			showConfirm();
		}
	}, [=] {
		setup(examples ? Page::Examples : Page::Confirm);
		label(tr::lng_purple_delete_mine_count_error(tr::now));
		focus();
	});
}

void DeleteMineBox::showExamples() {
	setup(Page::Examples);
	_exampleHeader = label(tr::lng_purple_delete_mine_counting(tr::now));
	focus();
}

void DeleteMineBox::updateExamples(const DeleteMineScan &scan, bool finished) {
	if (finished && !scan.count) {
		_exampleHeader->setText(emptyMessage());
		return;
	}
	_exampleHeader->setText(finished
		? tr::lng_purple_delete_mine_examples_total(tr::now,
			lt_count, scan.count,
			lt_size, QString::number(scan.examples.size()))
		: tr::lng_purple_delete_mine_examples_loading(tr::now,
			lt_size, QString::number(scan.count)));
	if (!_rendered && !scan.examples.empty()) {
		label(tr::lng_purple_delete_mine_preview_keys(tr::now), st::boxDividerLabel);
	}
	for (; _rendered < int(scan.examples.size()); ++_rendered) {
		const auto example = scan.examples[_rendered];
		choice(ExampleLabel(example), Qt::Key_unknown, [=] { jumpTo(example); });
	}
	if (_rows->hasFocus() && !_choices.empty()) {
		select(_cursor);
	}
	if (finished) {
		setReviewButton();
	}
}

void DeleteMineBox::setReviewButton() {
	_confirm = _box->addButton(tr::lng_purple_delete_mine_review(), [=] {
		crl::on_main(this, [=] { showConfirm(); });
	});
	_confirm->setFocusPolicy(Qt::StrongFocus);
}

void DeleteMineBox::jumpTo(const DeleteMineExample &entry) {
	const auto controller = _controller.get();
	if (!controller || !_complete || !_request || _closing) {
		return;
	}
	const auto weak = _controller;
	const auto peer = _peer;
	const auto topicRoot = _topicRoot;
	RememberPreview(controller, { *_request, _selection, std::move(_scan) });
	_closing = true;
	_box->closeBox();
	if (topicRoot) {
		controller->showRepliesForMessage(
			peer->owner().history(peer), MsgId(topicRoot), MsgId(entry.id),
			Window::SectionShow::Way::Forward);
	} else {
		controller->showPeerHistory(peer, Window::SectionShow::Way::Forward, MsgId(entry.id));
	}
	controller->showToast(Ui::Toast::Config{
		.text = tr::lng_purple_delete_mine_return_to_preview(tr::now, tr::link),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton button) {
			if (const auto current = weak.get(); current && button == Qt::LeftButton) {
				ShowDeleteMine(current, peer, topicRoot);
			}
			return false;
		},
		.acceptinput = true,
		.duration = crl::time(8000),
	});
}

void DeleteMineBox::showConfirm() {
	if (!_complete || !_request || _closing) {
		return;
	}
	setup(Page::Confirm);
	const auto count = _request->count;
	if (!count) {
		label(emptyMessage());
		focus();
		return;
	}
	label(tr::lng_purple_delete_mine_warning(
		tr::now, lt_count, count, lt_name, _peer->name()));
	label(summary(), st::boxDividerLabel);
	label(_request->path == DeleteMinePath::ChannelAdmin
		? tr::lng_purple_delete_mine_fast(tr::now)
		: tr::lng_purple_delete_mine_batches(tr::now), st::boxDividerLabel);
	if (!_topicRoot && _request->range.all() && _request->rules.unfiltered()
		&& CanDeleteMineReactions(_peer)) {
		_reactions = _rows->add(object_ptr<Ui::Checkbox>(
			_rows, tr::lng_purple_delete_mine_reactions(tr::now), false));
		_reactions->setFocusPolicy(Qt::StrongFocus);
	}
	if (HasQueuedDeleteMine(&_peer->session())) {
		label(tr::lng_purple_delete_mine_queue_full(tr::now), st::boxDividerLabel);
		focus();
		return;
	}
	_queue = DeleteMineCurrent(&_peer->session()).active();
	if (_queue) {
		label(tr::lng_purple_delete_mine_queue_offer(tr::now), st::boxDividerLabel);
	}
	label(_queue
		? tr::lng_purple_delete_mine_queue_keys(tr::now)
		: tr::lng_purple_delete_mine_confirm_keys(tr::now), st::boxDividerLabel);
	_confirm = _box->addButton(
		_queue ? tr::lng_purple_delete_mine_queue() : tr::lng_box_delete(),
		[=] { crl::on_main(this, [=] { confirm(); }); },
		st::attentionBoxButton);
	_confirm->setFocusPolicy(Qt::StrongFocus);
	QWidget::setTabOrder(_reactions
		? static_cast<QWidget*>(_reactions.data())
		: static_cast<QWidget*>(_rows.get()), _confirm);
	focus();
}

void DeleteMineBox::confirm() {
	if (!_confirm || !_complete || !_request || _closing) {
		return;
	}
	const auto controller = _controller.get();
	if (!controller || controller->showFrozenError()) {
		return;
	}
	_request->removeReactions = _reactions && _reactions->checked();
	if (SubmitDeleteMine(*_request, _queue)) {
		_closing = true;
		_box->closeBox();
	} else {
		showConfirm();
	}
}

void DeleteMineBox::back() {
	if (_page == Page::Rules) {
		_closing = true;
		_box->closeBox();
	} else if (_page == Page::Custom) {
		showRange();
	} else if (_page == Page::Confirm && _fromExamples && _complete) {
		showExamples();
		updateExamples(_scan, true);
	} else {
		showRules();
	}
}

void DeleteMineBox::focus() {
	if (_page == Page::Custom) {
		_from->setFocus();
	} else if (!_choices.empty()) {
		select(_cursor);
	} else {
		_rows->setFocus();
	}
}

bool DeleteMineBox::eventFilter(QObject *object, QEvent *event) {
	const auto type = event->type();
	if (_confirm && object == _confirm && (type == QEvent::FocusIn || type == QEvent::FocusOut)) {
		_confirm->setBrushOverride(type == QEvent::FocusIn
			? std::make_optional(QBrush(_confirm->st().textBgOver->c))
			: std::nullopt);
	}
	if (_closing || !_box->isVisible() || (type != QEvent::KeyPress
		&& type != QEvent::ShortcutOverride)) {
		return false;
	}
	const auto widget = qobject_cast<QWidget*>(object);
	if (!widget || (!(_box == widget || _box->isAncestorOf(widget))
		&& widget != _confirm && widget != _back)) {
		return false;
	}
	const auto &key = *static_cast<QKeyEvent*>(event);
	if (type == QEvent::ShortcutOverride) {
		if (key.key() == Qt::Key_Escape || key.key() == Qt::Key_Return
			|| key.key() == Qt::Key_Enter) {
			event->accept();
			return true;
		}
		return false;
	}
	return keyPress(key);
}

bool DeleteMineBox::keyPress(const QKeyEvent &event) {
	const auto key = ModalPhysicalKey(event);
	const auto mods = event.modifiers() & ~Qt::KeypadModifier;
	const auto enter = key == Qt::Key_Return || key == Qt::Key_Enter;
	if (!mods && (key == Qt::Key_Escape || key == Qt::Key_Q)) {
		if (!event.isAutoRepeat()) {
			crl::on_main(this, [=] { back(); });
		}
		return true;
	}
	const auto direct = key == Qt::Key_D && mods == Qt::ShiftModifier;
	if (_page == Page::Confirm) {
		if (direct || (enter && !mods)) {
			if (!event.isAutoRepeat()) {
				if (_back && _back->hasFocus() && !direct) {
					crl::on_main(this, [=] { back(); });
				} else if (_confirm && (direct || _confirm->hasFocus())) {
					crl::on_main(this, [=] { confirm(); });
				}
			}
			return true;
		}
	} else if (direct && (_page == Page::Rules || _page == Page::Examples)) {
		if (!event.isAutoRepeat()) {
			crl::on_main(this, [=] {
				if (_page == Page::Rules) {
					startScan(false);
				} else {
					showConfirm();
				}
			});
		}
		return true;
	} else if (!mods && key == Qt::Key_V && _page == Page::Rules) {
		if (!event.isAutoRepeat()) {
			crl::on_main(this, [=] { startScan(true); });
		}
		return true;
	} else if (!mods && enter && _page == Page::Custom) {
		if (!event.isAutoRepeat()) {
			crl::on_main(this, [=] {
				if (_back && _back->hasFocus()) {
					back();
				} else if (_from->hasFocus()) {
					_through->setFocus();
				} else {
					chooseDates();
				}
			});
		}
		return true;
	} else if (!mods && !_choices.empty()) {
		const auto direction = (key == Qt::Key_Down || key == Qt::Key_J) ? 1
			: (key == Qt::Key_Up || key == Qt::Key_K) ? -1 : 0;
		if (direction) {
			select(_cursor + direction);
			return true;
		}
		const auto i = ranges::find(_choices, key, &Choice::key);
		if (key != Qt::Key_unknown && i != end(_choices)) {
			if (!event.isAutoRepeat()) {
				activate(int(i - begin(_choices)));
			}
			return true;
		}
	}
	return false;
}

[[nodiscard]] QString ResultText(DeleteMineProgress progress) {
	switch (progress.phase) {
	case DeleteMinePhase::Deleted:
		return tr::lng_purple_delete_mine_done(tr::now, lt_count, progress.deleted);
	case DeleteMinePhase::Stopped:
		if (progress.remaining >= 0) {
			return tr::lng_purple_delete_mine_stopped_count(
				tr::now,
				lt_size, QString::number(progress.deleted),
				lt_total, QString::number(progress.total),
				lt_amount, QString::number(progress.remaining));
		}
		return tr::lng_purple_delete_mine_stopped(
			tr::now,
			lt_size,
			QString::number(progress.deleted),
			lt_total,
			QString::number(progress.total));
	case DeleteMinePhase::Failed:
		return progress.remaining < 0
			? tr::lng_purple_delete_mine_result_unknown(tr::now)
			: tr::lng_purple_delete_mine_remaining(tr::now, lt_count, progress.remaining);
	default: Unexpected("Delete Mine result.");
	}
}

class DeleteMineStrip final : public Ui::RpWidget {
public:
	DeleteMineStrip(
		not_null<Ui::RpWidget*> parent,
		not_null<Window::SessionController*> controller,
		Fn<void()> relayout);

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	bool eventFilter(QObject *object, QEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;

private:
	void refresh();
	void arrange();
	void open();

	const not_null<Window::SessionController*> _controller;
	Ui::LinkButton _title;
	Ui::LinkButton _cancel;
	Ui::PeerUserpicView _avatar;
	DeleteMineProgress _progress;
	QString _statusText;
	bool _concealed = false;
};

DeleteMineStrip::DeleteMineStrip(
		not_null<Ui::RpWidget*> parent,
		not_null<Window::SessionController*> controller,
		Fn<void()> relayout)
: RpWidget(parent)
, _controller(controller)
, _title(this, QString())
, _cancel(this, tr::lng_cancel(tr::now)) {
	setObjectName(u"purple-delete-mine-strip"_q);
	hide();
	setFocusPolicy(Qt::StrongFocus);
	_title.setFocusPolicy(Qt::StrongFocus);
	_cancel.setFocusPolicy(Qt::StrongFocus);
	_title.installEventFilter(this);
	_cancel.installEventFilter(this);
	installEventFilter(this);
	_title.setClickedCallback([=] { open(); });
	_cancel.setClickedCallback([=] { CancelDeleteMine(&_controller->session()); });
	DeleteMineUpdates(&_controller->session()) | rpl::on_next([=](DeleteMineProgress next) {
		const auto visible = next.phase != DeleteMinePhase::Idle;
		const auto changed = visible == isHidden();
		const auto ended = _progress.active() && !next.active() && visible;
		if (_progress.peer != next.peer) {
			_avatar = {};
		}
		_progress = next;
		setVisible(visible);
		refresh();
		if (changed) {
			relayout();
		}
		if (ended && _controller->widget()->isActiveWindow()) {
			_controller->showToast(ResultText(next));
		}
	}, lifetime());
	SettingsChanges() | rpl::on_next([=] { refresh(); }, lifetime());
}

void DeleteMineStrip::refresh() {
	_concealed = _progress.peer
		&& _progress.peer->owner().history(_progress.peer)->purpleHiddenFromView();
	if (!_progress.peer) {
		return;
	}
	const auto active = _progress.active();
	_statusText = !active ? ResultText(_progress)
		: (_progress.phase == DeleteMinePhase::Waiting)
		? tr::lng_purple_delete_mine_waiting(tr::now)
		: (_progress.phase == DeleteMinePhase::Stopping)
		? tr::lng_purple_delete_mine_stopping(tr::now)
		: tr::lng_purple_delete_mine_progress(
			tr::now,
			lt_size,
			QString::number(_progress.deleted),
			lt_total,
			QString::number(_progress.total));
	setAccessibleName(_concealed
		? _statusText
		: (_progress.peer->name() + u" · "_q + _statusText));
	_cancel.setVisible(active && _progress.phase != DeleteMinePhase::Stopping);
	arrange();
	update();
}

void DeleteMineStrip::arrange() {
	const auto pad = st::purpleDeleteMineStripInset;
	const auto start = 2 * pad + st::purpleDeleteMineAvatarSize;
	const auto cancelWidth = _cancel.isHidden() ? 0 : _cancel.naturalWidth();
	const auto titleWidth = std::max(width() - start - cancelWidth - 2 * pad, 0);
	auto text = _statusText;
	if (_progress.peer && !_concealed) {
		const auto suffix = u" · "_q + _statusText;
		const auto &button = st::defaultLinkButton;
		const auto nameWidth = titleWidth - button.padding.left()
			- button.padding.right() - button.font->width(suffix);
		if (nameWidth > button.font->width(u"…"_q)) {
			text = button.font->elided(_progress.peer->name(), nameWidth) + suffix;
		}
	}
	_title.setText(text);
	_title.resizeToWidth(titleWidth);
	_title.moveToLeft(start, (height() - _title.height()) / 2);
	_cancel.resizeToWidth(cancelWidth);
	_cancel.moveToRight(pad, (height() - _cancel.height()) / 2);
}

void DeleteMineStrip::resizeEvent(QResizeEvent *event) {
	RpWidget::resizeEvent(event);
	arrange();
}

void DeleteMineStrip::paintEvent(QPaintEvent *event) {
	auto p = QPainter(this);
	p.fillRect(event->rect(), st::windowBg);
	const auto size = st::purpleDeleteMineAvatarSize;
	const auto left = st::purpleDeleteMineStripInset;
	const auto top = (height() - size) / 2;
	if (_progress.peer && !_concealed) {
		_progress.peer->paintUserpicLeft(p, _avatar, left, top, width(), size);
	} else {
		auto highQuality = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowSubTextFg);
		p.drawEllipse(style::rtlrect(left, top, size, size, width()));
	}
	const auto line = st::purpleDeleteMineProgressLine;
	p.fillRect(0, height() - line, width(), line, st::boxDividerBg);
	if (_progress.total > 0) {
		const auto amount = int(int64(width()) * _progress.deleted / _progress.total);
		p.fillRect(style::rtlrect(0, height() - line, amount, line, width()), st::windowActiveTextFg);
	}
}

void DeleteMineStrip::open() {
	if (const auto peer = _progress.peer) {
		_controller->showPeerHistory(peer->id);
	}
}

void DeleteMineStrip::mouseReleaseEvent(QMouseEvent *event) {
	if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
		open();
	}
}

bool DeleteMineStrip::eventFilter(QObject *object, QEvent *event) {
	if (event->type() != QEvent::KeyPress) {
		return false;
	}
	const auto key = static_cast<QKeyEvent*>(event);
	if (key->modifiers() & ~Qt::KeypadModifier) {
		return false;
	}
	if (key->key() == Qt::Key_C || (object == &_cancel
		&& (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter))) {
		CancelDeleteMine(&_controller->session());
		return true;
	}
	if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
		open();
		return true;
	}
	return false;
}

[[nodiscard]] DeleteMineStrip *FindStrip(not_null<const Ui::RpWidget*> parent) {
	return static_cast<DeleteMineStrip*>(parent->findChild<Ui::RpWidget*>(
		u"purple-delete-mine-strip"_q, Qt::FindDirectChildrenOnly));
}

} // namespace

void AddDeleteMineMenuAction(
		not_null<Window::SessionController*> controller,
		const Dialogs::EntryState &activeChat,
		not_null<Ui::PopupMenu*> menu) {
	using Section = Dialogs::EntryState::Section;
	const auto peer = activeChat.key.peer();
	if (!CanDeleteMine(peer) || (activeChat.section != Section::History
		&& !(activeChat.section == Section::Replies && activeChat.key.topic())
		&& !(activeChat.section == Section::ChatsList && peer->isForum()))) {
		return;
	}
	const auto weak = base::make_weak(controller);
	const auto topic = activeChat.key.topic();
	const auto topicRoot = topic ? int(topic->rootId().bare) : 0;
	CountDeleteMine(menu, {
		.peer = peer,
		.rules = { .keepPinned = false },
		.topicRoot = topicRoot,
	}, true, [=](int count) {
		if (!count || !menu->isVisible() || !weak) {
			return;
		}
		menu->addAction(tr::lng_purple_delete_mine_menu(tr::now), [=] {
			if (const auto strong = weak.get()) {
				ShowDeleteMine(strong, peer, topicRoot);
			}
		}, &st::menuIconDelete);
	}, [] {});
}

void ShowDeleteMine(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		int topicRoot) {
	if (CanDeleteMine(peer) && !controller->showFrozenError()) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			new DeleteMineBox(box, controller, peer, topicRoot);
		}));
	}
}

void AttachDeleteMineStrip(
		not_null<Ui::RpWidget*> parent,
		not_null<Window::SessionController*> controller,
		Fn<void()> relayout) {
	new DeleteMineStrip(parent, controller, std::move(relayout));
}

int DeleteMineStripHeight(not_null<const Ui::RpWidget*> parent) {
	const auto strip = FindStrip(parent);
	return strip && !strip->isHidden() ? st::purpleDeleteMineStripHeight : 0;
}

void PlaceDeleteMineStrip(
		not_null<Ui::RpWidget*> parent,
		int left,
		int top,
		int width) {
	if (const auto strip = FindStrip(parent)) {
		strip->setGeometryToLeft(left, top, width, st::purpleDeleteMineStripHeight);
		strip->raise();
	}
}

} // namespace Purple
