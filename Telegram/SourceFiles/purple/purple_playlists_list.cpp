#include "purple/purple_playlists_list.h"

#include "lang/lang_keys.h"
#include "purple/purple_playlist_song_list.h"
#include "ui/controls/keys_legend.h"
#include "ui/painter.h"

#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainterPath>

#include "styles/style_keys_legend.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_purple_music.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

namespace Purple {
namespace {

[[nodiscard]] int RowHeight() {
	return st::normalFont->height * 3;
}

[[nodiscard]] int ArtSize() {
	return st::normalFont->height * 2;
}

[[nodiscard]] int Padding() {
	return st::boxRowPadding.left();
}

[[nodiscard]] Ui::KeysLegend::St CapStyle() {
	return {
		.titleStyle = &st::keysLegendTitleStyle,
		.titleFg = &st::keysLegendTitleFg,
		.titleSkip = st::keysLegendTitleSkip,
		.rowSkip = st::keysLegendRowSkip,
		.capStyle = &st::keysLegendCapStyle,
		.capHeight = st::keysLegendCapHeight,
		.capMinWidth = st::keysLegendCapMinWidth,
		.capMaxWidth = st::keysLegendCapMaxWidth,
		.capPadding = st::keysLegendCapPadding,
		.capRadius = st::keysLegendCapRadius,
		.capSkip = st::keysLegendCapSkip,
		.capBg = &st::keysLegendCapBg,
		.capBorder = &st::keysLegendCapBorder,
		.capFg = &st::keysLegendCapFg,
		.textSkip = st::keysLegendTextSkip,
		.textWidth = st::keysLegendTextWidth,
		.textMinWidth = st::keysLegendTextMinWidth,
		.textFg = &st::keysLegendTextFg,
	};
}

void PaintHeart(QPainter &p, QRectF r, QColor color) {
	const auto at = [&](double x, double y) {
		return QPointF(r.x() + x * r.width(), r.y() + y * r.height());
	};
	auto path = QPainterPath(at(.5, .92));
	path.cubicTo(at(.1, .62), at(0, .38), at(.18, .17));
	path.cubicTo(at(.34, 0), at(.5, .12), at(.5, .26));
	path.cubicTo(at(.5, .12), at(.66, 0), at(.82, .17));
	path.cubicTo(at(1, .38), at(.9, .62), at(.5, .92));
	p.setPen(Qt::NoPen);
	p.setBrush(color);
	p.drawPath(path);
}

[[nodiscard]] const style::icon *RowGlyph(const PlaylistKeyRow &row) {
	using Icon = PlaylistKeyRow::Icon;
	switch (row.icon) {
	case Icon::Folder: return &st::menuIconShowInFolder;
	case Icon::Hyper: return &st::menuIconFave;
	case Icon::Deleted: return &st::menuIconDelete;
	case Icon::Add: return &st::menuIconAdd;
	case Icon::AddFolder: return &st::menuIconAddToFolder;
	case Icon::Action: return row.glyph;
	case Icon::Liked:
	case Icon::Playlist: return nullptr;
	}
	return nullptr;
}

} // namespace

PlaylistKeyList::PlaylistKeyList(QWidget *parent)
: RpWidget(parent) {
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
	resizeToWidth(st::boxWideWidth);
}

void PlaylistKeyList::setRows(std::vector<PlaylistKeyRow> rows, const QString &cursorId) {
	const auto keep = cursorId.isEmpty()
		? (current() ? current()->id : QString())
		: cursorId;
	_rows = std::move(rows);
	refilter(keep);
}

void PlaylistKeyList::setFilter(const QString &text) {
	const auto trimmed = text.trimmed();
	if (_filter == trimmed) return;
	_filter = trimmed;
	refilter(current() ? current()->id : QString());
}

void PlaylistKeyList::setEmptyState(QString title, QString hint) {
	_emptyTitle = std::move(title);
	_emptyHint = std::move(hint);
	update();
}

void PlaylistKeyList::setActivated(Fn<void(PlaylistKeyRow)> callback) {
	_activated = std::move(callback);
}

void PlaylistKeyList::setKeyHandler(Fn<bool(not_null<QKeyEvent*>)> handler) {
	_keyHandler = std::move(handler);
}

const PlaylistKeyRow *PlaylistKeyList::current() const {
	return (_selected >= 0 && _selected < int(_visible.size()))
		? &_rows[_visible[_selected]]
		: nullptr;
}

int PlaylistKeyList::visibleCount() const {
	return int(_visible.size());
}

QString PlaylistKeyList::filter() const {
	return _filter;
}

void PlaylistKeyList::refilter(const QString &keepId) {
	_visible.clear();
	for (auto i = 0; i != int(_rows.size()); ++i) {
		const auto &row = _rows[i];
		if (row.pinned || _filter.isEmpty()
			|| row.title.contains(_filter, Qt::CaseInsensitive)) {
			_visible.push_back(i);
		}
	}
	auto index = _visible.empty() ? -1 : 0;
	for (auto i = 0; i != int(_visible.size()); ++i) {
		if (!keepId.isEmpty() && _rows[_visible[i]].id == keepId) {
			index = i;
			break;
		}
	}
	_hovered = _pressed = -1;
	_selected = -1;
	resizeToWidth(width());
	select(index);
	update();
}

void PlaylistKeyList::select(int index) {
	if (_visible.empty()) {
		_selected = -1;
		return;
	}
	index = std::clamp(index, 0, int(_visible.size()) - 1);
	if (_selected == index) return;
	_selected = index;
	update();
	_cursorMoves.fire(rowRect(index));
}

void PlaylistKeyList::move(int delta) {
	select((_selected < 0 ? 0 : _selected) + delta);
}

void PlaylistKeyList::moveToEdge(bool last) {
	select(last ? int(_visible.size()) - 1 : 0);
}

void PlaylistKeyList::activateCurrent() {
	if (const auto row = current(); row && _activated) {
		const auto copy = *row;
		_activated(copy);
	}
}

rpl::producer<QRect> PlaylistKeyList::cursorMoves() const {
	return _cursorMoves.events();
}

int PlaylistKeyList::resizeGetHeight(int newWidth) {
	return _visible.empty()
		? st::normalFont->height * 7
		: int(_visible.size()) * RowHeight();
}

QRect PlaylistKeyList::rowRect(int index) const {
	return QRect(0, index * RowHeight(), width(), RowHeight());
}

int PlaylistKeyList::rowAt(QPoint position) const {
	if (!rect().contains(position) || _visible.empty()) return -1;
	const auto index = position.y() / RowHeight();
	return (index < int(_visible.size())) ? index : -1;
}

void PlaylistKeyList::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	auto hq = PainterHighQualityEnabler(p);
	if (_visible.empty()) {
		const auto padding = Padding();
		const auto inner = rect().marginsRemoved({ padding, 0, padding, 0 });
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		const auto title = QRect(inner.x(), st::normalFont->height * 2,
			inner.width(), st::semiboldFont->height);
		p.drawText(title, Qt::AlignCenter, _filter.isEmpty()
			? _emptyTitle
			: tr::lng_purple_playlists_no_match(tr::now));
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		const auto hint = QRect(inner.x(), title.bottom() + st::normalFont->height / 2,
			inner.width(), st::normalFont->height * 3);
		p.drawText(hint, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, _emptyHint);
		return;
	}
	const auto clip = e->rect();
	const auto from = std::max(0, clip.top() / RowHeight());
	const auto till = std::min(int(_visible.size()), clip.bottom() / RowHeight() + 1);
	for (auto i = from; i < till; ++i) {
		paintRow(p, i, rowRect(i));
	}
}

void PlaylistKeyList::paintArt(Painter &p, const PlaylistKeyRow &row, QRect rect) const {
	using Icon = PlaylistKeyRow::Icon;
	const auto radius = st::purpleMusicCoverRadius;
	if (row.icon == Icon::Playlist) {

		PaintMusicSleeve(p, rect, row.title, QString(), QImage());
		return;
	}
	p.setPen(Qt::NoPen);
	if (row.icon == Icon::Liked) {
		auto gradient = QLinearGradient(rect.topLeft(), rect.bottomRight());
		gradient.setColorAt(0., QColor(0xf4, 0x5c, 0x8a));
		gradient.setColorAt(1., QColor(0x8e, 0x3b, 0xd6));
		p.setBrush(gradient);
		p.drawRoundedRect(rect, radius, radius);
		const auto inset = rect.width() / 4.;
		PaintHeart(p, QRectF(rect).adjusted(inset, inset * 1.1, -inset, -inset * .9), Qt::white);
		return;
	}
	p.setBrush(row.danger ? st::attentionBoxButton.textBgOver : st::windowBgOver);
	p.drawRoundedRect(rect, radius, radius);
	if (const auto glyph = RowGlyph(row)) {
		glyph->paintInCenter(p, rect, row.danger ? st::attentionButtonFg->c : st::menuIconColor->c);
	}
}

void PlaylistKeyList::paintRow(Painter &p, int index, QRect rect) const {
	const auto &row = _rows[_visible[index]];
	const auto cursor = (index == _selected);
	const auto focused = hasFocus();
	if (cursor || index == _hovered) {
		p.fillRect(rect, st::windowBgOver);
		if (cursor && focused) {
			p.fillRect(style::rtlrect(0, rect.y(), st::lineWidth * 3, rect.height(), width()),
				st::windowActiveTextFg);
		}
	}
	const auto padding = Padding();
	const auto art = ArtSize();
	const auto artRect = style::rtlrect(padding, rect.y() + (rect.height() - art) / 2,
		art, art, width());
	paintArt(p, row, artRect);
	auto trailing = padding;
	const auto capStyle = CapStyle();
	if (!row.key.isEmpty()) {
		const auto cap = Ui::KeysLegend::MakeCap(row.key, capStyle);
		const auto x = rtl() ? trailing : (width() - trailing - cap.width);
		Ui::KeysLegend::PaintCap(p, cap, x, rect.y() + (rect.height() - cap.height) / 2, capStyle);
		trailing += cap.width + padding / 2;
	}
	p.setFont(st::normalFont);
	if (!row.detail.isEmpty()) {
		const auto detailWidth = st::normalFont->width(row.detail);
		p.setPen(st::windowSubTextFg);
		const auto detail = style::rtlrect(width() - trailing - detailWidth, rect.y(),
			detailWidth, rect.height(), width());
		p.drawText(detail, Qt::AlignVCenter | (rtl() ? Qt::AlignLeft : Qt::AlignRight), row.detail);
		trailing += detailWidth + padding / 2;
	}
	if (row.checked) {
		const auto side = st::normalFont->height;
		const auto check = style::rtlrect(width() - trailing - side,
			rect.y() + (rect.height() - side) / 2, side, side, width());
		p.setPen(QPen(st::windowActiveTextFg, st::lineWidth * 2));
		p.setBrush(Qt::NoBrush);
		p.drawLine(check.left() + side / 5, check.center().y(),
			check.left() + side / 2 - 1, check.bottom() - side / 4);
		p.drawLine(check.left() + side / 2 - 1, check.bottom() - side / 4,
			check.right() - side / 6, check.top() + side / 4);
		trailing += side + padding / 2;
	}
	const auto textLeft = padding + art + padding;
	const auto textWidth = std::max(0, width() - textLeft - trailing);
	p.setFont(cursor ? st::semiboldFont : st::normalFont);
	p.setPen(row.danger ? st::attentionButtonFg : st::windowFg);
	const auto font = cursor ? st::semiboldFont : st::normalFont;
	const auto title = style::rtlrect(textLeft, rect.y(), textWidth, rect.height(), width());
	p.drawText(title, Qt::AlignVCenter | (rtl() ? Qt::AlignRight : Qt::AlignLeft),
		font->elided(row.title, textWidth));
}

void PlaylistKeyList::keyPressEvent(QKeyEvent *e) {
	const auto key = e->key();
	const auto mods = e->modifiers() & ~Qt::KeypadModifier;
	const auto plain = !(mods & ~Qt::ShiftModifier);
	const auto pendingG = std::exchange(_pendingG, false);
	if (plain && key == Qt::Key_G && !(mods & Qt::ShiftModifier)) {
		if (pendingG) {
			moveToEdge(false);
		} else {
			_pendingG = true;
		}
		return;
	}
	if (_keyHandler && _keyHandler(e)) {
		return;
	}
	if (key == Qt::Key_Down || (plain && !mods && key == Qt::Key_J)) {
		move(1);
	} else if (key == Qt::Key_Up || (plain && !mods && key == Qt::Key_K)) {
		move(-1);
	} else if (key == Qt::Key_Home) {
		moveToEdge(false);
	} else if (key == Qt::Key_End || (plain && key == Qt::Key_G)) {
		moveToEdge(true);
	} else if (key == Qt::Key_PageDown) {
		move(std::max(1, parentWidget()->height() / RowHeight() - 1));
	} else if (key == Qt::Key_PageUp) {
		move(-std::max(1, parentWidget()->height() / RowHeight() - 1));
	} else if (key == Qt::Key_Return || key == Qt::Key_Enter
		|| (plain && !mods && key == Qt::Key_L) || key == Qt::Key_Space) {
		if (!e->isAutoRepeat()) activateCurrent();
	} else {
		RpWidget::keyPressEvent(e);
	}
}

void PlaylistKeyList::mouseMoveEvent(QMouseEvent *e) {
	const auto index = rowAt(e->pos());
	if (_hovered != index) {
		_hovered = index;
		setCursor(index >= 0 ? style::cur_pointer : style::cur_default);
		update();
	}
}

void PlaylistKeyList::mousePressEvent(QMouseEvent *e) {
	_pressed = (e->button() == Qt::LeftButton) ? rowAt(e->pos()) : -1;
	if (_pressed >= 0) {
		setFocus();
		select(_pressed);
	}
}

void PlaylistKeyList::mouseReleaseEvent(QMouseEvent *e) {
	const auto pressed = std::exchange(_pressed, -1);
	if (pressed >= 0 && pressed == rowAt(e->pos()) && e->button() == Qt::LeftButton) {
		select(pressed);
		activateCurrent();
	}
}

void PlaylistKeyList::leaveEventHook(QEvent *e) {
	if (_hovered >= 0) {
		_hovered = -1;
		update();
	}
}

void PlaylistKeyList::focusInEvent(QFocusEvent *e) {
	RpWidget::focusInEvent(e);
	if (_selected >= 0) _cursorMoves.fire(rowRect(_selected));
	update();
}

void PlaylistKeyList::focusOutEvent(QFocusEvent *e) {
	RpWidget::focusOutEvent(e);
	_pendingG = false;
	update();
}

PlaylistKeyHints::PlaylistKeyHints(QWidget *parent)
: RpWidget(parent) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
}

void PlaylistKeyHints::setHints(std::vector<PlaylistKeyHint> hints) {
	_hints = std::move(hints);
	resizeToWidth(width());
	update();
}

std::vector<PlaylistKeyHints::Placed> PlaylistKeyHints::layout(int width, int *height) const {
	const auto st = CapStyle();
	const auto padding = Padding();
	const auto lineHeight = std::max(st.capHeight, st::normalFont->height) + st::normalFont->height / 2;
	auto result = std::vector<Placed>();
	auto x = padding;
	auto y = st::normalFont->height / 2;
	for (const auto &hint : _hints) {
		auto itemWidth = st::normalFont->width(hint.label) + st.textSkip;
		for (const auto &key : hint.keys) {
			itemWidth += Ui::KeysLegend::MakeCap(key, st).width + st.capSkip;
		}
		if (x > padding && x + itemWidth > width - padding) {
			x = padding;
			y += lineHeight;
		}
		result.push_back({ hint, QPoint(x, y) });
		x += itemWidth + padding;
	}
	*height = _hints.empty() ? 0 : (y + lineHeight);
	return result;
}

int PlaylistKeyHints::resizeGetHeight(int newWidth) {
	auto height = 0;
	std::ignore = layout(newWidth, &height);
	return height;
}

void PlaylistKeyHints::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto st = CapStyle();
	auto height = 0;
	const auto rowHeight = std::max(st.capHeight, st::normalFont->height);
	for (const auto &placed : layout(width(), &height)) {
		auto x = placed.position.x();
		const auto y = placed.position.y();
		auto itemWidth = st::normalFont->width(placed.hint.label) + st.textSkip;
		for (const auto &key : placed.hint.keys) {
			itemWidth += Ui::KeysLegend::MakeCap(key, st).width + st.capSkip;
		}
		if (rtl()) x = width() - x - itemWidth;
		for (const auto &key : placed.hint.keys) {
			const auto cap = Ui::KeysLegend::MakeCap(key, st);
			Ui::KeysLegend::PaintCap(p, cap, x, y + (rowHeight - cap.height) / 2, st);
			x += cap.width + st.capSkip;
		}
		x += st.textSkip;
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(QRect(x, y, st::normalFont->width(placed.hint.label) + 1, rowHeight),
			Qt::AlignVCenter | Qt::AlignLeft, placed.hint.label);
	}
}

} // namespace Purple
