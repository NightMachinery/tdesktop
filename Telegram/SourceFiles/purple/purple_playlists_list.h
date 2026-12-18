#pragma once

#include "ui/rp_widget.h"
#include "ui/style/style_core_types.h"

#include <QtCore/QStringList>

class Painter;

namespace Purple {

struct PlaylistKeyRow {
	enum class Icon {
		Liked,
		Playlist,
		Folder,
		Hyper,
		Deleted,
		Add,
		AddFolder,
		Action,
	};

	QString id;
	QString title;
	QString detail;
	QString key;
	Icon icon = Icon::Playlist;
	const style::icon *glyph = nullptr;
	bool danger = false;
	bool checked = false;
	bool pinned = false;
};

class PlaylistKeyList final : public Ui::RpWidget {
public:
	explicit PlaylistKeyList(QWidget *parent);

	void setRows(std::vector<PlaylistKeyRow> rows, const QString &cursorId = {});
	void setFilter(const QString &text);
	void setEmptyState(QString title, QString hint);
	void setActivated(Fn<void(PlaylistKeyRow)> callback);
	void setKeyHandler(Fn<bool(not_null<QKeyEvent*>)> handler);

	[[nodiscard]] const PlaylistKeyRow *current() const;
	[[nodiscard]] int visibleCount() const;
	[[nodiscard]] QString filter() const;
	void move(int delta);
	void moveToEdge(bool last);
	void activateCurrent();

	[[nodiscard]] rpl::producer<QRect> cursorMoves() const;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void focusInEvent(QFocusEvent *e) override;
	void focusOutEvent(QFocusEvent *e) override;

private:
	void refilter(const QString &keepId);
	void select(int index);
	[[nodiscard]] int rowAt(QPoint position) const;
	[[nodiscard]] QRect rowRect(int index) const;
	void paintRow(Painter &p, int index, QRect rect) const;
	void paintArt(Painter &p, const PlaylistKeyRow &row, QRect rect) const;

	std::vector<PlaylistKeyRow> _rows;
	std::vector<int> _visible;
	QString _filter;
	QString _emptyTitle;
	QString _emptyHint;
	Fn<void(PlaylistKeyRow)> _activated;
	Fn<bool(not_null<QKeyEvent*>)> _keyHandler;
	rpl::event_stream<QRect> _cursorMoves;
	int _selected = -1;
	int _hovered = -1;
	int _pressed = -1;
	bool _pendingG = false;

};

struct PlaylistKeyHint {
	QStringList keys;
	QString label;
};

class PlaylistKeyHints final : public Ui::RpWidget {
public:
	explicit PlaylistKeyHints(QWidget *parent);

	void setHints(std::vector<PlaylistKeyHint> hints);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;

private:
	struct Placed {
		PlaylistKeyHint hint;
		QPoint position;
	};
	[[nodiscard]] std::vector<Placed> layout(int width, int *height) const;

	std::vector<PlaylistKeyHint> _hints;

};

} // namespace Purple
