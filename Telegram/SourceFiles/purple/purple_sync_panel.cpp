/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_sync_panel.h"

#include "purple/purple_keys.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "ui/abstract_button.h"
#include "ui/controls/keys_legend.h"
#include "ui/painter.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"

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

class SyncFooter final : public Ui::RpWidget {
public:
	explicit SyncFooter(QWidget *parent) : RpWidget(parent) {
		setFixedHeight(st::keysLegendCapHeight + st::boxRowPadding.top()
			+ st::boxRowPadding.bottom());
		style::PaletteChanged() | rpl::on_next([=] { update(); }, lifetime());
	}

	void setState(SyncPanel::KeyContext state) {
		_state = state;
		update();
	}

protected:
	void paintEvent(QPaintEvent*) override {
		auto p = Painter(this);
		const auto st = Ui::KeysLegend::St{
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
		const auto edge = st::boxRowPadding.left();
		const auto gap = st::keysLegendTextSkip;
		const auto y = (height() - st.capHeight) / 2;
		const auto font = QFont(st::normalFont);
		const auto metrics = QFontMetrics(font);
		const auto back = _state.editing ? u"list"_q : u"back"_q;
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
			p.setPen(st::windowSubTextFg);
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
		paint(u"RET"_q, _state.hasFilter ? u"choose"_q : u"select"_q, backX - gap);
		x = std::max(edge, backX);
		paint(u"Esc"_q, back, width() - edge);
	}

private:
	SyncPanel::KeyContext _state;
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
	SyncFooter *_footer = nullptr;
	std::vector<std::unique_ptr<SyncPage>> _pages;
	rpl::variable<QString> _title;
	bool _resizing = false;
};

SyncPageHost::SyncPageHost(not_null<Ui::GenericBox*> box)
: RpWidget(box)
, _box(box) {
	box->setTitle(_title.value());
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
		page->setContext(previous->_contextText, QString());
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
		_title = page->_title;
		_box->setCloseByOutsideClick(page->_canCloseByOutside);
		_footer->setState(state);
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
	const auto action = SyncPanel::ResolveKey(*key, ModalPhysicalKey(*key), context);
	using Action = SyncPanel::KeyAction;
	if (action == Action::Unhandled) {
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

SyncPage::SyncPage(QWidget *parent, not_null<SyncPageHost*> panel)
: VerticalLayout(parent)
, _panel(panel)
, _context(add(object_ptr<Ui::FlatLabel>(
	this,
	QString(),
	st::boxDividerLabel), st::boxRowPadding)) {
	setFocusPolicy(Qt::StrongFocus);
	_context->hide();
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
	return st::boxRowPadding;
}

void SyncPage::push(Build build) {
	_panel->push(std::move(build));
}

void SyncPage::confirm(Confirmation confirmation) {
	push([confirmation = std::move(confirmation)](not_null<SyncPage*> page) mutable {
		page->setTitle(rpl::duplicate(confirmation.confirmText));
		page->add(object_ptr<Ui::FlatLabel>(
			page,
			std::move(confirmation.text),
			st::boxLabel), st::boxRowPadding);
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
	_contextText = account.isEmpty() ? destination
		: destination.isEmpty() ? account
		: account + u"  /  "_q + destination;
	_context->setText(_contextText);
	_context->setToolTip(_contextText);
	_context->setVisible(!_contextText.isEmpty());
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
		_selected->setSynteticOver(false);
		_selected.clear();
	}
}

void SyncPage::select(not_null<Ui::AbstractButton*> button) {
	if (button->focusPolicy() == Qt::NoFocus) {
		button->setFocusPolicy(Qt::StrongFocus);
	}
	if (_selected.data() != button.get()) {
		if (_selected) {
			_selected->setSynteticOver(false);
		}
		_selected = button.get();
	}
	_selected->setSynteticOver(true);
	_panel->reveal(button);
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

Ui::RoundButton *SyncPage::addButton(
		rpl::producer<QString> text,
		Fn<void()> click) {
	const auto result = add(object_ptr<Ui::RoundButton>(
		this,
		std::move(text),
		st::defaultLightButton), st::boxRowPadding);
	result->setClickedCallback(std::move(click));
	return result;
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
