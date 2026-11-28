/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_sync_panel.h"

#include "purple/purple_keys.h"
#include "purple/purple_keys_colors.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "ui/abstract_button.h"
#include "ui/controls/keys_legend.h"
#include "ui/painter.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"

#include <QtGui/QTextBlock>
#include <QtGui/QTextLayout>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QApplication>
#include <algorithm>
#include <memory>

#include "styles/style_keys_legend.h"
#include "styles/style_layers.h"
#include "styles/style_purple_sync_panel.h"
#include "styles/style_widgets.h"

namespace Purple {

namespace {

constexpr auto kFilterChoice = "purpleSyncFilterChoice";

Ui::KeysLegend::St KeyStyle() {
	return {
		.capStyle = &st::keysLegendCapStyle,
		.capHeight = st::keysLegendCapHeight,
		.capMinWidth = st::keysLegendCapMinWidth,
		.capMaxWidth = st::keysLegendCapMaxWidth,
		.capPadding = st::keysLegendCapPadding,
		.capRadius = st::keysLegendCapRadius,
		.capBg = &st::keysLegendCapBg,
		.capBorder = &st::keysLegendCapBorder,
		.capFg = &st::keysLegendCapFg,
	};
}

void PaintLine(
		Painter &p,
		QRect rect,
		const QString &text,
		style::font font,
		QColor ink,
		Qt::Alignment alignment = Qt::AlignLeft) {
	if (rect.width() > 0) {
		p.setFont(font);
		p.setPen(ink);
		p.drawText(rect, alignment | Qt::AlignVCenter,
			QFontMetrics(font).elidedText(text, Qt::ElideRight, rect.width()));
	}
}

class SyncHeader final : public Ui::RpWidget {
public:
	explicit SyncHeader(QWidget *parent) : RpWidget(parent) {
		style::PaletteChanged() | rpl::on_next([=] { update(); }, lifetime());
	}

	void setText(QString title, QString account, QString destination) {
		_title = std::move(title);
		_account = std::move(account);
		_destination = std::move(destination);
		setAccessibleName(_title);
		setAccessibleDescription(_account + u"  "_q + _destination);
		setToolTip(accessibleDescription().trimmed());
		resizeToWidth(width());
		update();
	}

protected:
	int resizeGetHeight(int) override {
		return st::purpleSyncHeaderTop + st::purpleSyncHeaderTitleHeight
			+ st::purpleSyncHeaderGap
			+ ((_account.isEmpty() && _destination.isEmpty()) ? 0
				: st::purpleSyncChipHeight + st::purpleSyncHeaderGap);
	}

	void paintEvent(QPaintEvent*) override {
		auto p = Painter(this);
		p.fillRect(rect(), st::boxBg);
		p.setRenderHint(QPainter::Antialiasing);
		const auto edge = st::purpleSyncPanelEdge;
		const auto available = std::max(0, width() - 2 * edge);
		const auto bg = st::boxBg->c;
		const auto fg = ModalUi::ReadableText(st::boxTextFg->c, bg);
		PaintLine(p, { edge, st::purpleSyncHeaderTop, available,
			st::purpleSyncHeaderTitleHeight }, _title, st::purpleSyncHeaderTitle, fg);
		if (!_account.isEmpty() || !_destination.isEmpty()) {
			const auto pad = st::purpleSyncStatusGap;
			const auto y = height() - st::purpleSyncChipHeight - st::purpleSyncHeaderGap;
			const auto h = st::purpleSyncChipHeight;
			const auto chip = _account.isEmpty() ? 0 : std::clamp(
				st::purpleSyncSmallFont->width(_account) + 2 * pad,
				0,
				_destination.isEmpty() ? available : (available / 2));
			if (chip > 0) {
				const auto fill = st::boxDividerBg->c;
				p.setPen(Qt::NoPen);
				p.setBrush(fill);
				p.drawRoundedRect(QRect(edge, y, chip, h),
					st::purpleSyncRowRadius, st::purpleSyncRowRadius);
				PaintLine(p, { edge + pad, y, chip - 2 * pad, h }, _account,
					st::purpleSyncSmallFont, ModalUi::ReadableText(fg, fill));
			}
			const auto start = chip ? chip + pad : 0;
			PaintLine(p, { edge + start, y, available - start, h },
				_destination, st::purpleSyncSmallFont,
				ModalUi::ReadableText(st::windowSubTextFg->c, bg));
		}
		p.fillRect(edge, height() - st::purpleSyncDivider, available,
			st::purpleSyncDivider, st::boxDividerBg);
	}

private:
	QString _title;
	QString _account;
	QString _destination;
};

class SyncFooter final : public Ui::RpWidget {
public:
	explicit SyncFooter(QWidget *parent) : RpWidget(parent) {
		setFixedHeight(st::keysLegendCapHeight + st::boxRowPadding.top()
			+ st::boxRowPadding.bottom());
		style::PaletteChanged() | rpl::on_next([=] { update(); }, lifetime());
	}

	void setState(SyncPanel::KeyContext state, QString enter, QString escape, QString shortcuts) {
		_state = state;
		_enter = std::move(enter);
		_escape = std::move(escape);
		_shortcuts = std::move(shortcuts);
		update();
	}

protected:
	void paintEvent(QPaintEvent*) override {
		auto p = Painter(this);
		p.fillRect(rect(), st::boxBg);
		const auto edge = st::purpleSyncPanelEdge;
		p.fillRect(edge, 0, width() - 2 * edge, st::purpleSyncDivider, st::boxDividerBg);
		const auto st = KeyStyle();
		const auto gap = st::keysLegendTextSkip;
		const auto y = (height() - st.capHeight) / 2;
		const auto font = QFont(st::normalFont);
		const auto metrics = QFontMetrics(font);
		const auto back = _state.editing ? u"list"_q : _state.hasQuery ? u"clear"_q : _escape;
		const auto keyWidth = [&](const QString &label) {
			return Ui::KeysLegend::MakeCap(label, st).width;
		};
		const auto backWidth = keyWidth(u"Esc"_q) + gap + metrics.horizontalAdvance(back);
		const auto backX = width() - edge - backWidth;
		auto x = edge;
		const auto paint = [&](const QString &key, const QString &label, int limit) {
			const auto cap = Ui::KeysLegend::MakeCap(key, st);
			const auto labelWidth = metrics.horizontalAdvance(label);
			const auto end = x + cap.width + gap + labelWidth;
			if (end > limit) {
				return;
			}
			Ui::KeysLegend::PaintCap(p, cap, x, y, st);
			p.setFont(font);
			p.setPen(ModalUi::ReadableText(st::windowSubTextFg->c, st::boxBg->c));
			p.drawText(QRect(end - labelWidth, y, labelWidth, cap.height),
				Qt::AlignVCenter | Qt::AlignLeft, label);
			x = end + 2 * gap;
		};
		if (_state.modal && !_state.editing && _state.hasFilter) {
			paint(u"i or /"_q, u"filter"_q, backX - gap);
		}
		paint(_state.modal
			? (_state.editing ? u"C-n/C-p"_q : u"j/k"_q)
			: u"↑/↓"_q, u"move"_q, backX - gap);
		paint(u"RET"_q, _state.hasFilter ? u"choose"_q : _enter, backX - gap);
		if (_state.modal && !_shortcuts.isEmpty()) {
			const auto maxWidth = backX - gap - x;
			PaintLine(p, { x, y, maxWidth, st.capHeight }, _shortcuts,
				st::purpleSyncSmallFont, ModalUi::ReadableText(st::windowSubTextFg->c, st::boxBg->c));
		}
		x = std::max(edge, backX);
		paint(u"Esc"_q, back, width() - edge);
	}

private:
	SyncPanel::KeyContext _state;
	QString _enter;
	QString _escape;
	QString _shortcuts;
};

} // namespace

class SyncPageHost final : public Ui::RpWidget {
public:
	explicit SyncPageHost(not_null<Ui::GenericBox*> box);
	void push(SyncPage::Build build);
	void pop(not_null<SyncPage*> source);
	void refreshChrome();
	void reveal(not_null<Ui::AbstractButton*> button);
	[[nodiscard]] not_null<Ui::GenericBox*> box() const;

protected:
	bool eventFilter(QObject *watch, QEvent *event) override;
	int resizeGetHeight(int newWidth) override;

private:
	[[nodiscard]] SyncPage *active() const;
	void updatePage();

	const not_null<Ui::GenericBox*> _box;
	SyncHeader *_header = nullptr;
	SyncFooter *_footer = nullptr;
	std::vector<std::unique_ptr<SyncPage>> _pages;
	bool _resizing = false;
};

SyncPageHost::SyncPageHost(not_null<Ui::GenericBox*> box)
: RpWidget(box)
, _box(box) {
	_header = box->setPinnedToTopContent(object_ptr<SyncHeader>(box));
	box->setCloseByEscape(false);
	box->setFocusCallback([=] {
		if (const auto page = active()) {
			page->focusPage();
		}
	});
	_footer = box->setPinnedToBottomContent(object_ptr<SyncFooter>(box));
	box->boxClosing() | rpl::on_next([=] {
		auto listeners = std::vector<QPointer<SyncPage>>();
		listeners.reserve(_pages.size());
		for (const auto &page : _pages) {
			listeners.emplace_back(page.get());
		}
		for (const auto &page : listeners) {
			if (page) {
				page->notifyClosing();
			}
		}
	}, lifetime());
	ModalKeysEnabledChanges() | rpl::on_next([=] {
		refreshChrome();
	}, lifetime());
	qApp->installEventFilter(this);
}

void SyncPageHost::push(SyncPage::Build build) {
	const auto previous = active();
	if (previous) {
		previous->hide();
	}
	auto next = std::make_unique<SyncPage>(this, this);
	const auto page = next.get();
	if (previous) {
		page->setContext(previous->_account, previous->_destination);
	}
	_pages.push_back(std::move(next));
	const auto weak = QPointer(this);
	build(page);
	if (!weak || active() != page) {
		return;
	}
	page->heightValue() | rpl::on_next([=] {
		if (!_resizing && active() == page) {
			resizeToWidth(width());
		}
	}, page->lifetime());
	page->show();
	updatePage();
}

void SyncPageHost::pop(not_null<SyncPage*> source) {
	if (active() != source.get()) {
		return;
	}
	if (_pages.size() < 2) {
		_box->closeBox();
		return;
	}
	const auto retired = _pages.back().release();
	_pages.pop_back();
	retired->hide();
	retired->deleteLater();
	const auto weak = QPointer(this);
	retired->notifyClosing();
	if (weak) {
		active()->show();
		updatePage();
	}
}

void SyncPageHost::refreshChrome() {
	if (const auto page = active()) {
		const auto state = page->keyContext(ModalKeysEnabled());
		_header->setText(page->_title, page->_account, page->_destination);
		_box->setCloseByOutsideClick(page->_canCloseByOutside);
		_footer->setState(state, page->_enter, page->_escape, page->_shortcuts);
		for (const auto button : page->findChildren<QWidget*>()) {
			if (const auto row = dynamic_cast<SyncRow*>(button)) {
				row->setKeyVisible(state.modal && !state.hasFilter);
			}
		}
	}
}

void SyncPageHost::reveal(not_null<Ui::AbstractButton*> button) {
	_box->scrollToWidget(button);
}

not_null<Ui::GenericBox*> SyncPageHost::box() const {
	return _box;
}

SyncPage *SyncPageHost::active() const {
	return _pages.empty() ? nullptr : _pages.back().get();
}

void SyncPageHost::updatePage() {
	refreshChrome();
	resizeToWidth(width());
	_box->scrollToY(0);
	active()->focusPage();
}

int SyncPageHost::resizeGetHeight(int newWidth) {
	const auto page = active();
	if (!page) {
		return 0;
	}
	_resizing = true;
	page->resizeToWidth(newWidth);
	_resizing = false;
	return page->height();
}

bool SyncPageHost::eventFilter(QObject *watch, QEvent *event) {
	const auto page = active();
	const auto widget = qobject_cast<QWidget*>(watch);
	if (!page || !widget || (widget != _box.get() && widget != page
		&& !page->isAncestorOf(widget))) {
		return false;
	}
	if (event->type() == QEvent::Show) {
		if (const auto button = dynamic_cast<Ui::AbstractButton*>(widget)) {
			button->setFocusPolicy(Qt::StrongFocus);
		}
		return false;
	}
	if (!_box->isBoxShown() || QApplication::activePopupWidget()
		|| !_box->isActiveWindow()) {
		return false;
	}
	if (event->type() == QEvent::FocusIn) {
		if (const auto button = dynamic_cast<Ui::AbstractButton*>(widget);
			button && page->isAncestorOf(button) && !button->isDisabled()) {
			page->select(button);
		}
		refreshChrome();
	}
	if (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) {
		return false;
	}
	const auto key = static_cast<QKeyEvent*>(event);
	const auto context = page->keyContext(ModalKeysEnabled());
	const auto physical = ModalPhysicalKey(*key);
	const auto action = SyncPanel::ResolveKey(*key, physical, context);
	using Action = SyncPanel::KeyAction;
	const auto shortcut = (action == Action::Unhandled)
		? page->shortcut(SyncPanel::RowShortcut(*key, physical, context))
		: nullptr;
	if (action == Action::Unhandled && !shortcut) {
		return false;
	}
	event->accept();
	if (event->type() == QEvent::ShortcutOverride) {
		return true;
	}
	Core::App().updateNonIdle();
	if (action == Action::Consume) {
		return true;
	}
	const auto motion = SyncPanel::IsMotion(action);
	if (context.modal ? !AllowModalLayerKey(*key, page, motion)
		: (key->isAutoRepeat() && !motion)) {
		return true;
	}
	if (shortcut) {
		page->select(shortcut);
		shortcut->clicked(Qt::NoModifier, Qt::LeftButton);
		return true;
	}
	switch (action) {
	case Action::Next: page->moveSelection(1); break;
	case Action::Previous: page->moveSelection(-1); break;
	case Action::Activate: page->activate(); break;
	case Action::FocusFilter: page->_filter->setFocusFast(); break;
	case Action::FocusList: page->focusPage(); break;
	case Action::ClearFilter: page->_filter->setText(QString()); break;
	case Action::Back:
		if (page->_canCloseByEscape) {
			pop(page);
		}
		break;
	case Action::Consume:
	case Action::Unhandled: break;
	}
	return true;
}

SyncRow::SyncRow(
		QWidget *parent,
		rpl::producer<QString> label,
		QChar key,
		QString subtitle)
: Ui::AbstractButton(parent)
, _subtitle(std::move(subtitle))
, _shortcut(key) {
	setIsListItem(true);
	setFocusPolicy(Qt::StrongFocus);
	std::move(label) | rpl::on_next([=](QString text) {
		setLabel(std::move(text));
	}, lifetime());
	style::PaletteChanged() | rpl::on_next([=] { update(); }, lifetime());
}

void SyncRow::setValue(QString value) {
	if (_value != value) {
		_value = std::move(value);
		refreshAccessibility();
		update();
	}
}

void SyncRow::setLabel(QString label) {
	if (_label != label) {
		_label = std::move(label);
		refreshAccessibility();
		update();
	}
}

void SyncRow::setShown(bool shown) {
	_wrap->toggle(shown, anim::type::instant);
}

bool SyncRow::shown() const {
	return _wrap->toggled();
}

void SyncRow::setSelected(bool selected) {
	_selected = selected;
	update();
}

void SyncRow::setKeyVisible(bool visible) {
	_keyVisible = visible;
	update();
}

QChar SyncRow::shortcut() const {
	return _shortcut;
}

int SyncRow::resizeGetHeight(int) {
	return _subtitle.isEmpty() ? st::purpleSyncRowHeight : st::purpleSyncRowWithSubtitle;
}

void SyncRow::onStateChanged(State, StateChangeSource) {
	update();
}

void SyncRow::refreshAccessibility() {
	const auto details = _subtitle.isEmpty()
		? _value
		: _value.isEmpty() ? _subtitle : _subtitle + u" · "_q + _value;
	setAccessibleName(_label);
	setAccessibleDescription(details);
	setToolTip(details.isEmpty() ? _label : (_label + u" · "_q + details));
}

void SyncRow::paintEvent(QPaintEvent*) {
	auto p = Painter(this);
	p.setRenderHint(QPainter::Antialiasing);
	const auto bg = st::boxBg->c;
	const auto accent = st::windowActiveTextFg->c;
	const auto selected = _selected;
	const auto fill = selected ? ModalUi::BlendColor(bg, accent, .11)
		: isOver() && !isDisabled() ? st::windowBgOver->c : bg;
	p.setPen(Qt::NoPen);
	p.setBrush(fill);
	const auto radius = st::purpleSyncRowRadius;
	p.drawRoundedRect(rect(), radius, radius);
	if (selected) {
		const auto inset = st::purpleSyncSelectionInset;
		p.fillRect(0, inset, st::purpleSyncSelectionWidth,
			height() - 2 * inset, ModalUi::ReadableText(accent, fill));
	}
	const auto edge = st::purpleSyncRowInset;
	const auto dim = ModalUi::ReadableText(st::windowSubTextFg->c, fill);
	const auto fg = isDisabled() ? dim : ModalUi::ReadableText(st::boxTextFg->c, fill);
	const auto firstLine = _subtitle.isEmpty() ? height() : st::purpleSyncStatusLine;
	auto right = width() - edge;
	if (_keyVisible && !_shortcut.isNull()) {
		const auto style = KeyStyle();
		const auto cap = Ui::KeysLegend::MakeCap(QString(_shortcut), style);
		right -= cap.width;
		Ui::KeysLegend::PaintCap(p, cap, right, (firstLine - cap.height) / 2, style);
		right -= edge;
	}
	if (!_value.isEmpty()) {
		const auto font = st::purpleSyncSmallFont;
		const auto valueWidth = std::min(font->width(_value), width() / 3);
		right -= valueWidth;
		PaintLine(p, { right, 0, valueWidth, firstLine }, _value,
			font, dim, Qt::AlignRight);
		right -= edge;
	}
	PaintLine(p, { edge, 0, right - edge, firstLine }, _label,
		selected ? st::semiboldFont : st::normalFont, fg);
	if (!_subtitle.isEmpty()) {
		PaintLine(p, { edge, firstLine, width() - 2 * edge, height() - firstLine },
			_subtitle, st::purpleSyncSmallFont, dim);
	}
}

SyncStatus::SyncStatus(QWidget *parent) : RpWidget(parent) {
	style::PaletteChanged() | rpl::on_next([=] { update(); }, lifetime());
}

void SyncStatus::setState(SyncPanel::Activity state) {
	_state = state;
	refresh();
}

void SyncStatus::setText(QString text) {
	if (_detail != text) {
		_detail = std::move(text);
		refresh();
	}
}

const QString &SyncStatus::text() const {
	return _detail;
}

void SyncStatus::refresh() {
	setAccessibleName(SyncPanel::ActivityText(_state));
	setAccessibleDescription(_detail);
	setToolTip(_detail);
	resizeToWidth(width());
	update();
}

int SyncStatus::resizeGetHeight(int) {
	return 2 * st::purpleSyncStatusInset + st::purpleSyncStatusLine
		+ (_detail.isEmpty() ? 0 : st::purpleSyncStatusLine);
}

void SyncStatus::paintEvent(QPaintEvent*) {
	using Activity = SyncPanel::Activity;
	auto p = Painter(this);
	p.setRenderHint(QPainter::Antialiasing);
	const auto bg = st::boxBg->c;
	const auto tint = (_state == Activity::Connected) ? st::boxTextFgGood->c
		: (_state == Activity::Waiting || _state == Activity::Review || _state == Activity::Paused)
		? st::boxTextFgError->c : st::windowActiveTextFg->c;
	const auto accent = ModalUi::ReadableText(tint, bg);
	const auto y = st::purpleSyncStatusInset;
	const auto dot = st::purpleSyncStatusDot;
	const auto line = st::purpleSyncStatusLine;
	const auto start = dot + st::purpleSyncStatusGap;
	p.setPen(Qt::NoPen);
	p.setBrush(accent);
	p.drawEllipse(QRect(0, y + (line - dot) / 2, dot, dot));
	PaintLine(p, { start, y, width() - start, line },
		SyncPanel::ActivityText(_state), st::semiboldFont, accent);
	PaintLine(p, { start, y + line, width() - start, line }, _detail.simplified(),
		st::purpleSyncSmallFont, ModalUi::ReadableText(st::windowSubTextFg->c, bg));
}

SyncPage::SyncPage(QWidget *parent, not_null<SyncPageHost*> panel)
: VerticalLayout(parent)
, _panel(panel) {
	setFocusPolicy(Qt::StrongFocus);
}

void SyncPage::Show(not_null<Ui::GenericBox*> box, Build build) {
	const auto outer = box->getDelegate()->outerContainer();
	const auto available = outer ? outer->width() - 2 * st::purpleSyncPanelInset : 0;
	box->setWidth(available > 0
		? std::min(available, st::purpleSyncPanelWidth)
		: st::boxWideWidth);
	const auto host = box->addRow(object_ptr<SyncPageHost>(box), style::margins());
	host->push(std::move(build));
}

style::margins SyncPage::rowMargins() {
	return style::margins(
		st::purpleSyncPanelEdge,
		st::purpleSyncRowGap,
		st::purpleSyncPanelEdge,
		st::purpleSyncRowGap);
}

void SyncPage::push(Build build) {
	_panel->push(std::move(build));
}

void SyncPage::confirm(Confirmation confirmation) {
	push([confirmation = std::move(confirmation)](not_null<SyncPage*> page) mutable {
		page->setTitle(confirmation.title.isEmpty()
			? rpl::duplicate(confirmation.confirmText)
			: rpl::single(std::move(confirmation.title)));
		if (confirmation.activity) {
			const auto status = page->addStatus();
			status->setState(*confirmation.activity);
			status->setText(std::move(confirmation.detail));
		}
		page->add(object_ptr<Ui::FlatLabel>(
			page,
			std::move(confirmation.text),
			st::boxLabel), rowMargins());
		page->setFooter(u"select"_q, u"cancel"_q);
		const auto cancel = page->addButton(tr::lng_cancel(), [=] {
			page->closeBox();
		});
		page->addButton(std::move(confirmation.confirmText),
			[=, done = std::move(confirmation.confirmed)] {
				done(crl::guard(page, [=] { page->closeBox(); }));
			});
		page->setFocusCallback([=] { page->select(cancel); });
	});
}

void SyncPage::closeBox() {
	_panel->pop(this);
}

void SyncPage::setTitle(rpl::producer<QString> title) {
	_titleLifetime.destroy();
	std::move(title) | rpl::on_next([=](QString value) {
		_title = std::move(value);
		_panel->refreshChrome();
	}, _titleLifetime);
}

void SyncPage::setContext(QString account, QString destination) {
	_account = std::move(account);
	_destination = std::move(destination);
	_panel->refreshChrome();
}

void SyncPage::setFooter(QString enter, QString escape, QString shortcuts) {
	_enter = std::move(enter);
	_escape = std::move(escape);
	_shortcuts = std::move(shortcuts);
	_panel->refreshChrome();
}

SyncStatus *SyncPage::addStatus() {
	return addRow(object_ptr<SyncStatus>(this));
}

void SyncPage::setCloseByEscape(bool allow) {
	_canCloseByEscape = allow;
}

void SyncPage::setCloseByOutsideClick(bool allow) {
	_canCloseByOutside = allow;
	_panel->refreshChrome();
}

void SyncPage::setFocusCallback(Fn<void()> focus) {
	_focus = std::move(focus);
}

void SyncPage::setFilter(not_null<Ui::InputField*> field) {
	_filter = field.get();
	ListFilter::Mark(field->rawTextEdit());
	_panel->refreshChrome();
}

void SyncPage::markFilterChoice(not_null<Ui::AbstractButton*> button) {
	button->setProperty(kFilterChoice, true);
}

void SyncPage::refreshFilterSelection() {
	const auto actions = visibleActions(true);
	if (std::find(begin(actions), end(actions), _selected.data()) != end(actions)) {
		select(_selected.data());
	} else if (!actions.empty()) {
		select(actions.front());
	} else if (_selected) {
		if (const auto row = dynamic_cast<SyncRow*>(_selected.data())) {
			row->setSelected(false);
		} else {
			_selected->setSynteticOver(false);
		}
		_selected.clear();
	}
}

void SyncPage::select(not_null<Ui::AbstractButton*> button) {
	if (button->focusPolicy() == Qt::NoFocus) {
		button->setFocusPolicy(Qt::StrongFocus);
	}
	if (_selected.data() != button.get()) {
		if (_selected) {
			if (const auto row = dynamic_cast<SyncRow*>(_selected.data())) {
				row->setSelected(false);
			} else {
				_selected->setSynteticOver(false);
			}
		}
		_selected = button.get();
	}
	if (const auto row = dynamic_cast<SyncRow*>(button.get())) {
		row->setSelected(true);
	} else {
		button->setSynteticOver(true);
	}
	if (isVisible()) {
		_panel->reveal(button);
	}
}

void SyncPage::prefer(not_null<Ui::AbstractButton*> button) {
	if (const auto focused = QApplication::focusWidget();
		isVisible() && focused && isAncestorOf(focused)) {
		setFocus();
	}
	select(button);
}

std::shared_ptr<Ui::Show> SyncPage::uiShow() {
	return _panel->box()->uiShow();
}

rpl::producer<> SyncPage::boxClosing() const {
	return _closing.events();
}

void SyncPage::notifyClosing() {
	_closing.fire({});
}

SyncRow *SyncPage::addButton(
		rpl::producer<QString> text,
		Fn<void()> click,
		QChar shortcut,
		QString subtitle) {
	const auto wrap = add(object_ptr<Ui::SlideWrap<SyncRow>>(
		this, object_ptr<SyncRow>(
			this, std::move(text), shortcut, std::move(subtitle))), rowMargins());
	const auto row = wrap->entity();
	row->_wrap = wrap;
	row->setClickedCallback(std::move(click));
	return row;
}

SyncRow *SyncPage::shortcut(QChar key) const {
	if (!key.isNull()) {
		for (const auto button : visibleActions()) {
			if (const auto row = dynamic_cast<SyncRow*>(button); row && row->shortcut() == key) {
				return row;
			}
		}
	}
	return nullptr;
}

SyncPanel::KeyContext SyncPage::keyContext(bool modal) const {
	const auto editing = _filter && _filter->rawTextEdit()->hasFocus();
	const auto layout = editing
		? _filter->rawTextEdit()->textCursor().block().layout()
		: nullptr;
	return {
		.modal = modal,
		.hasFilter = _filter != nullptr,
		.editing = editing,
		.hasQuery = _filter && !_filter->getLastText().isEmpty(),
		.preedit = layout && !layout->preeditAreaText().isEmpty(),
	};
}

std::vector<Ui::AbstractButton*> SyncPage::visibleActions(bool filterChoices) const {
	auto result = std::vector<Ui::AbstractButton*>();
	for (const auto widget : findChildren<QWidget*>()) {
		if (const auto button = dynamic_cast<Ui::AbstractButton*>(widget)
			; button && button->isVisibleTo(this)
			&& button->isEnabled() && !button->isDisabled()
			&& (!filterChoices || button->property(kFilterChoice).toBool())) {
			result.push_back(button);
		}
	}
	std::stable_sort(begin(result), end(result), [&](auto a, auto b) {
		return a->mapTo(this, QPoint()).y() < b->mapTo(this, QPoint()).y();
	});
	return result;
}

void SyncPage::moveSelection(int step) {
	const auto actions = visibleActions(_filter != nullptr);
	if (actions.empty()) {
		return;
	}
	const auto selected = std::find(begin(actions), end(actions), _selected.data());
	const auto index = selected == end(actions) ? 0
		: std::clamp(int(selected - begin(actions)) + step, 0, int(actions.size()) - 1);
	select(actions[index]);
}

void SyncPage::activate() {
	const auto actions = visibleActions(keyContext(ModalKeysEnabled()).editing);
	const auto contains = [&](auto button) {
		return std::find(begin(actions), end(actions), button) != end(actions);
	};
	const auto button = contains(_selected.data()) ? _selected.data()
		: actions.empty() ? nullptr : actions.front();
	if (button) {
		button->clicked(Qt::NoModifier, Qt::LeftButton);
	}
}

void SyncPage::focusPage() {
	for (const auto button : visibleActions()) {
		button->setFocusPolicy(Qt::StrongFocus);
	}
	setFocus();
	const auto weak = QPointer(this);
	if (const auto focus = _focus) {
		focus();
	}
	if (!weak) {
		return;
	}
	if (const auto button = dynamic_cast<Ui::AbstractButton*>(QApplication::focusWidget())
		; button && isAncestorOf(button)) {
		select(button);
	} else if (!_selected || !_selected->isVisibleTo(this)) {
		moveSelection(0);
	} else {
		select(_selected.data());
	}
}

} // namespace Purple
