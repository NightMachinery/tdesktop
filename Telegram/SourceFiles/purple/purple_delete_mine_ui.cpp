#include "purple/purple_delete_mine.h"

#include "base/weak_ptr.h"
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
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_purple_delete_mine.h"

#include <QtGui/QKeyEvent>
#include <QtWidgets/QApplication>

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

class DeleteMineBox final : public QObject {
public:
	DeleteMineBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

private:
	enum class Page {
		Range,
		Custom,
		Preview,
	};

	void setup(Page page);
	void showRange();
	void showCustom();
	void chooseRange();
	void chooseDates();
	void showPreview(DeleteMineRange range);
	void showCount(int count);
	void confirm();
	void back();
	void focus();
	void label(QString text, const style::FlatLabel &st = st::boxLabel);
	[[nodiscard]] bool keyPress(const QKeyEvent &event);

	const not_null<Ui::GenericBox*> _box;
	const base::weak_ptr<Window::SessionController> _controller;
	const not_null<PeerData*> _peer;
	const not_null<Ui::VerticalLayout*> _rows;
	std::shared_ptr<Ui::RadiobuttonGroup> _presets;
	QPointer<Ui::InputField> _from;
	QPointer<Ui::InputField> _through;
	QPointer<Ui::Checkbox> _reactions;
	QPointer<Ui::RoundButton> _confirm;
	QPointer<Ui::AbstractButton> _back;
	std::unique_ptr<QObject> _countScope;
	std::optional<DeleteMineRequest> _request;
	QString _fromDate;
	QString _throughDate;
	Page _page = Page::Range;
	int _preset = 0;
	bool _queue = false;
	bool _closing = false;
};

DeleteMineBox::DeleteMineBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer)
: QObject(box)
, _box(box)
, _controller(base::make_weak(controller))
, _peer(peer)
, _rows(box->addRow(object_ptr<Ui::VerticalLayout>(box))) {
	_box->setTitle(tr::lng_purple_delete_mine_title());
	_box->setWidth(st::boxWidth);
	_box->setCloseByEscape(false);
	_box->setFocusCallback([=] { focus(); });
	_rows->setFocusPolicy(Qt::StrongFocus);
	qApp->installEventFilter(this);
	showRange();
}

void DeleteMineBox::setup(Page page) {
	_countScope.reset();
	_page = page;
	_rows->clear();
	_box->clearButtons();
	_confirm = nullptr;
	_back = _box->addLeftButton(
		(page == Page::Range ? tr::lng_cancel() : tr::lng_purple_delete_mine_back()),
		[=] { crl::on_main(this, [=] { back(); }); });
	_back->setFocusPolicy(Qt::StrongFocus);
}

void DeleteMineBox::label(QString text, const style::FlatLabel &st) {
	_rows->add(object_ptr<Ui::FlatLabel>(_rows, std::move(text), st));
}

void DeleteMineBox::showRange() {
	setup(Page::Range);
	label(tr::lng_purple_delete_mine_range(tr::now, lt_name, _peer->name()));
	_presets = std::make_shared<Ui::RadiobuttonGroup>(_preset);
	for (auto i = 0; i != int(kPresets.size()); ++i) {
		const auto hint = QChar(ushort(kPresetKeys[i])).toLower();
		const auto row = _rows->add(object_ptr<Ui::Radiobutton>(
			_rows,
			_presets,
			i,
			u"%1  ·  %2"_q.arg(hint).arg(PresetLabel(kPresets[i]))));
		row->setAccessibleName(PresetLabel(kPresets[i]));
	}
	_presets->setChangedCallback([=](int index) { _preset = index; });
	label(tr::lng_purple_delete_mine_range_keys(tr::now), st::boxDividerLabel);
	_confirm = _box->addButton(tr::lng_continue(), [=] {
		crl::on_main(this, [=] { chooseRange(); });
	});
	_confirm->setFocusPolicy(Qt::StrongFocus);
	focus();
}

void DeleteMineBox::showCustom() {
	setup(Page::Custom);
	label(tr::lng_purple_delete_mine_custom_help(tr::now));
	_from = _rows->add(object_ptr<Ui::InputField>(
		_rows, st::defaultInputField, tr::lng_purple_delete_mine_from(), _fromDate));
	_through = _rows->add(object_ptr<Ui::InputField>(
		_rows, st::defaultInputField, tr::lng_purple_delete_mine_through(), _throughDate));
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

void DeleteMineBox::chooseRange() {
	const auto preset = kPresets[_preset];
	if (preset == DeleteMinePreset::Custom) {
		showCustom();
	} else if (const auto range = DeleteMinePresetRange(
			preset, QDateTime::currentSecsSinceEpoch())) {
		showPreview(*range);
	}
}

void DeleteMineBox::chooseDates() {
	_fromDate = _from->getLastText().trimmed();
	_throughDate = _through->getLastText().trimmed();
	const auto from = QDate::fromString(_fromDate, Qt::ISODate);
	const auto through = QDate::fromString(_throughDate, Qt::ISODate);
	const auto range = DeleteMineCustomRange(from, through, QTimeZone::systemTimeZone());
	if (!from.isValid() || from.toString(Qt::ISODate) != _fromDate) {
		_from->showError();
	} else if (!through.isValid() || through.toString(Qt::ISODate) != _throughDate
		|| !range) {
		_through->showError();
	} else {
		showPreview(*range);
	}
}

void DeleteMineBox::showPreview(DeleteMineRange range) {
	setup(Page::Preview);
	_request = DeleteMineRequest{ _peer, range, DeleteMineMethod(_peer, range) };
	label(tr::lng_purple_delete_mine_counting(tr::now));
	focus();
	_countScope = std::make_unique<QObject>();
	CountDeleteMine(_countScope.get(), _peer, range, false, [=](int count) {
		showCount(count);
	}, [=] {
		setup(Page::Preview);
		label(tr::lng_purple_delete_mine_count_error(tr::now));
		focus();
	});
}

void DeleteMineBox::showCount(int count) {
	setup(Page::Preview);
	_request->count = count;
	if (!count) {
		label(tr::lng_purple_delete_mine_empty(tr::now));
		focus();
		return;
	}
	label(tr::lng_purple_delete_mine_warning(
		tr::now,
		lt_count,
		count,
		lt_name,
		_peer->name()));
	label(PresetLabel(kPresets[_preset]), st::boxDividerLabel);
	if (kPresets[_preset] == DeleteMinePreset::Custom) {
		label(u"%1  ·  %2"_q.arg(_fromDate, _throughDate), st::boxDividerLabel);
	}
	label(_request->path == DeleteMinePath::ChannelAdmin
		? tr::lng_purple_delete_mine_fast(tr::now)
		: tr::lng_purple_delete_mine_batches(tr::now), st::boxDividerLabel);
	if (CanDeleteMineReactions(_peer)) {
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
	if (_reactions) {
		QWidget::setTabOrder(_reactions, _confirm);
	} else {
		QWidget::setTabOrder(_rows, _confirm);
	}
	focus();
}

void DeleteMineBox::confirm() {
	if (!_confirm || !_request || _closing) {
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
		showCount(_request->count);
	}
}

void DeleteMineBox::back() {
	if (_page == Page::Range) {
		_closing = true;
		_box->closeBox();
	} else if (_page == Page::Preview && kPresets[_preset] == DeleteMinePreset::Custom) {
		showCustom();
	} else {
		showRange();
	}
}

void DeleteMineBox::focus() {
	if (_page == Page::Custom) {
		_from->setFocus();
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
	} else if (_page == Page::Preview) {
		const auto direct = key == Qt::Key_D && mods == Qt::ShiftModifier;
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
	} else if (!mods && enter) {
		if (!event.isAutoRepeat()) {
			crl::on_main(this, [=] {
				if (_back && _back->hasFocus()) {
					back();
				} else if (_page == Page::Range) {
					chooseRange();
				} else if (_from->hasFocus()) {
					_through->setFocus();
				} else {
					chooseDates();
				}
			});
		}
		return true;
	} else if (!mods && _page == Page::Range) {
		const auto direction = (key == Qt::Key_Down || key == Qt::Key_J) ? 1
			: (key == Qt::Key_Up || key == Qt::Key_K) ? -1 : 0;
		if (direction) {
			_presets->setValue(std::clamp(_preset + direction, 0, int(kPresets.size()) - 1));
			return true;
		}
		const auto i = ranges::find(kPresetKeys, key);
		if (i != end(kPresetKeys)) {
			if (!event.isAutoRepeat()) {
				_presets->setValue(int(i - begin(kPresetKeys)));
				crl::on_main(this, [=] { chooseRange(); });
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
	CountDeleteMine(menu, peer, {}, true, [=](int count) {
		if (!count || !menu->isVisible() || !weak) {
			return;
		}
		menu->addAction(tr::lng_purple_delete_mine_menu(tr::now), [=] {
			if (const auto strong = weak.get()) {
				ShowDeleteMine(strong, peer);
			}
		}, &st::menuIconDelete);
	}, [] {});
}

void ShowDeleteMine(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	if (CanDeleteMine(peer) && !controller->showFrozenError()) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			new DeleteMineBox(box, controller, peer);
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
