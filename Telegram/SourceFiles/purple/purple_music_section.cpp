#include "purple/purple_music_section.h"

#include "apiwrap.h"
#include "base/random.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "data/data_chat_filters.h"
#include "core/core_settings.h"
#include "mainwidget.h"
#include "data/data_document.h"
#include "data/data_folder.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/sender.h"
#include "purple/purple_config.h"
#include "purple/purple_keys.h"
#include "purple/purple_media_seek.h"
#include "purple/purple_keys_ui.h"
#include "purple/purple_notices.h"
#include "purple/purple_privacy_screen.h"
#include "purple/purple_copy.h"
#include "purple/purple_music_bookmark.h"
#include "purple/purple_music_diagnostics.h"
#include "purple/purple_music_index_service.h"
#include "purple/purple_music_scanner.h"
#include "purple/purple_music_now_playing.h"
#include "purple/purple_music_widgets.h"
#include "purple/purple_music_source_roster.h"
#include "purple/purple_playlist_player.h"
#include "purple/purple_playlist_song_list.h"
#include "purple/purple_playlists_box.h"
#include "purple/purple_playlists_menu.h"
#include "purple/purple_playlists_resolver.h"
#include "purple/purple_playlists_service.h"
#include "rpl/variable.h"
#include "settings/settings_common.h"
#include "storage/storage_account.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/popup_menu.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/layer_widget.h"
#include "ui/text/format_values.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/section_memento.h"
#include "window/section_widget.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_boxes.h"
#include "styles/style_settings.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_purple_music.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

#include <QtCore/QDateTime>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtGui/QClipboard>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include "ui/painter.h"
#include <QtGui/QTextBlock>
#include <QtGui/QTextLayout>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>
#include <deque>
#include <set>

namespace Purple {
namespace {

constexpr auto kHideChatsPref = "purple.music.show-chats";
constexpr auto kSearchPageSize = 100;
constexpr auto kRefreshDelay = crl::time(180);
constexpr auto kListSeekSeconds = 5;
rpl::event_stream<Main::Session*> MusicFolderChanges;
rpl::event_stream<bool> MusicHideChatsChanges;

QString MusicBookmarkOrgLink(const MusicBookmark &bookmark) {
	auto label = bookmark.title;
	if (!bookmark.performer.isEmpty()) {
		if (!label.isEmpty()) label += u" · "_q;
		label += bookmark.performer;
	}
	for (auto &ch : label) {
		if (ch.isSpace() || ch.category() == QChar::Other_Control) ch = u' ';
		else if (ch == u'[') ch = u'(';
		else if (ch == u']') ch = u')';
	}
	label = label.simplified();
	const auto target = u"[[purpleaudio:"_q + bookmark.token + u']';
	return label.isEmpty() ? target + u']' : target + u'[' + label + u"]]"_q;
}

bool MusicWindowCurrent(not_null<Window::SessionController*> controller) {
	const auto &session = controller->session();
	return !Core::App().passcodeLocked()
		&& !controller->window().locked()
		&& !session.account().loggingOut()
		&& session.account().maybeSession() == &session
		&& controller->window().sessionController() == controller;
}

class MusicSection final : public Window::SectionWidget {
public:
	MusicSection(QWidget *parent, not_null<Window::SessionController*> controller);

	bool showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) override;
	std::shared_ptr<Window::SectionMemento> createMemento() override;
	QRect floatPlayerAvailableRect() override;
	bool floatPlayerHandleWheelEvent(QEvent *) override;
	[[nodiscard]] bool allowsModalKeys(QWidget *focus) const;
	[[nodiscard]] bool searchContains(QWidget *widget) const;
	void focusSearch(bool search);
	void navigate(TrackListAction action, int repeat);
	void act(MusicTrackAction action, uint64_t key = 0);

private:
	enum class CatalogRead {
		Reload,
		Append,
		Scan,
		Tail,
	};

	void doSetInnerFocus() override;
	void keyPressEvent(QKeyEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	[[nodiscard]] bool current() const;
	[[nodiscard]] FilterId folder() const;
	[[nodiscard]] bool inRoster(quint64 peer) const;
	[[nodiscard]] bool rosterCurrent() const;
	void reset(bool keepRows = false);
	void refresh(bool force = false);
	void syncScan();
	void read(CatalogRead mode);
	void render();
	void updateListHeight();
	void setStatus(const QString &text);
	void updateStatus();
	void showMenu(not_null<Ui::IconButton*> button, std::optional<QString> playlistShortcut);
	void toggleTrack(quint64 documentId);
	void markTracks(std::vector<uint64_t> ids);
	void updateSelection();
	void updatePlayback();
	bool playSelection(bool visibleOnly = false);
	void saveSelection(const std::vector<MusicIndexEntry> &tracks, bool visibleOnly);
	[[nodiscard]] PlaylistResolveSong resolveSong(const MusicIndexEntry &entry) const;
	[[nodiscard]] std::optional<PlaylistAddSongInput> captureTrack(
		const MusicIndexEntry &entry) const;
	void play(quint64 documentId);
	void copyOrgLink(quint64 documentId);
	void fillTrackActions(not_null<Ui::PopupMenu*> menu, uint64_t key);
	void performTrackAction(MusicTrackAction action, const std::vector<PlaylistMessage> &messages);
	void playResolved(const MusicIndexEntry &entry);

	not_null<Ui::VerticalLayout*> _content;
	not_null<Ui::InputField*> _search;
	not_null<Ui::SlideWrap<Ui::FlatLabel>*> _status;
	Ui::SlideWrap<Ui::RoundButton> *_more = nullptr;
	Ui::RpWidget *_playChosen = nullptr;
	QPointer<PlaylistSongList> _list;
	base::unique_qptr<Ui::PopupMenu> _menu;
	uint64_t _scanRoute = 0;
	Ui::RpWidget *_progress = nullptr;
	base::Timer _readTimer;
	FilterId _folder = 0;
	std::optional<MusicIndexScope> _scope;
	std::vector<quint64> _peers;
	std::vector<MusicIndexEntry> _rows;
	std::vector<MusicIndexEntry> _selection;
	rpl::variable<int> _selectionCount = 0;
	rpl::variable<int> _hiddenSelectionCount = 0;
	QString _displayedSearch;
	std::optional<MusicIndexCursor> _cursor;
	uint64_t _unfilteredCursor = 0;
	int _unfilteredTop = 0;
	bool _restoreUnfiltered = false;
	std::unique_ptr<DesktopPlaylistResolver> _resolver;
	std::unique_ptr<DesktopPlaylistResolver> _bookmarkResolver;
	std::unique_ptr<DesktopPlaylistResolver> _actionResolver;
	uint64_t _route = 0;
	uint64_t _query = 0;
	quint64 _loadingDocument = 0;
	bool _moreAvailable = false;
	bool _tail = false;
	bool _reading = false;
	bool _snapshotHeld = false;
	bool _savingSelection = false;
	QString _indexError;
	qint64 _totalIndexedTracks = 0;
	QString _transientNotice;

};

class MusicMemento final : public Window::SectionMemento {
public:
	object_ptr<Window::SectionWidget> createWidget(
			QWidget *parent,
			not_null<Window::SessionController*> controller,
			Window::Column column,
			const QRect &geometry) override {
		if (column == Window::Column::Third) return nullptr;
		auto result = object_ptr<MusicSection>(parent, controller);
		result->setGeometry(geometry);
		return result;
	}

};

MusicSection::MusicSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Window::SectionWidget(parent, controller)
, _content(Ui::CreateChild<Ui::VerticalLayout>(this))
, _search(_content->add(MakeMusicFilter(_content, MusicEffectiveShortcuts().filter),
	st::purpleMusicSearchMargin))
, _status(_content->add(object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
	_content,
	object_ptr<Ui::FlatLabel>(_content, QString(), st::boxLabel),
	st::purpleMusicStatusMargin)))
, _readTimer([=] {
	read(_search->getLastText().trimmed() == _displayedSearch
		? CatalogRead::Scan : CatalogRead::Reload);
}) {
	_progress = Ui::CreateChild<Ui::RpWidget>(_content);
	_progress->setAttribute(Qt::WA_TransparentForMouseEvents);
	_progress->paintRequest() | rpl::on_next([=] {
		const auto &s = MusicScan(session()).diagnostics;
		auto p = Painter(_progress);
		p.fillRect(_progress->rect(), st::windowBgOver);
		const auto w = _progress->width();
		const auto span = std::clamp(
			int(w * (s.chatsScanned + s.chatsFailed + 1.) / (s.chatsToScan + 1)),
			0, w);
		p.fillRect(style::rtlrect(0, 0, span, _progress->height(), w), st::windowActiveTextFg);
	}, lifetime());
	_search->geometryValue() | rpl::on_next([=](QRect rect) {
		_progress->setGeometry(rect.x(), rect.bottom() + st::lineWidth,
			rect.width(), 2 * st::lineWidth);
	}, lifetime());
	setFocusPolicy(Qt::StrongFocus);
	const auto keys = MusicEffectiveShortcuts();
	_content->insert(0, MakeMusicHeader(
		_content,
		keys.playlists,
		[=] { controller->showBackFromStack(); },
		[=] { if (current()) ShowPlaylistsBox(controller); },
		[=](not_null<Ui::IconButton*> button, std::optional<QString> playlistShortcut) {
			showMenu(button, std::move(playlistShortcut));
		}
	), st::purpleMusicListMargin);
	_content->insert(1, MakeMusicNowPlaying(_content, &session(), true, keys), st::purpleMusicNowMargin);
	_content->insert(2, MakeMusicViewControl(_content, MusicTilesValue(), [](bool tiles) {
		if (tiles != MusicTiles()) ToggleMusicTiles();
	}, keys.view), st::purpleMusicActionMargin);

	const auto addAction = [=](
			rpl::producer<QString> text,
			const style::RoundButton &buttonStyle,
			style::align align,
			Fn<void()> callback) {
		const auto wrap = _content->add(object_ptr<Ui::SlideWrap<Ui::RoundButton>>(
			_content,
			object_ptr<Ui::RoundButton>(_content, std::move(text), buttonStyle),
			st::purpleMusicActionMargin), align);
		wrap->entity()->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		wrap->entity()->setClickedCallback(std::move(callback));
		return wrap;
	};
	const auto folder = addAction(tr::lng_purple_music_source(),
		st::defaultLightButton, style::al_left,
		[=] { ChooseMusicSourceFolder(controller); });
	const auto updateFolderButton = [=] {
		const auto selected = this->folder();
		const auto &filters = session().data().chatsFilters();
		const auto exists = selected > 0 && !Data::IsPurpleView(selected)
			&& (!filters.loaded()
				|| std::ranges::find(filters.list(), selected, &Data::ChatFilter::id)
					!= filters.list().end());
		folder->toggle(!exists, anim::type::instant);
	};
	auto changes = MusicFolderChanges.events()
		| rpl::filter([=](Main::Session *session) { return session == &this->session(); })
		| rpl::to_empty;
	rpl::merge(session().data().chatsFilters().changed(), std::move(changes))
		| rpl::on_next(updateFolderButton, lifetime());
	updateFolderButton();
	_list = _content->add(object_ptr<PlaylistSongList>(
		_content, std::vector<PlaylistSongListRow>(), 0, 0,
		[=](uint64_t id) { play(id); },
		Fn<void(std::vector<uint64_t>)>(), PlaylistSongList::Mode::Library),
		st::purpleMusicListMargin);
	_list->setArtworkSession(&session());
	const auto refreshLiked = [=] {
		ReadAccountPlaylists(&session(), crl::guard(this, [=](PlaylistAccountResult result) {
			if (result) _list->setLikedSongs(LikedSongs(result.snapshot));
		}));
	};
	AccountPlaylistEdits() | rpl::filter([=](not_null<Main::Session*> edited) {
		return edited == &session();
	}) | rpl::on_next(refreshLiked, lifetime());
	refreshLiked();
	MusicTilesValue() | rpl::on_next([=](bool tiles) {
		_list->setTiles(tiles);
	}, lifetime());
	_list->setSelectionActions([=](uint64_t id) { toggleTrack(id); },
		[=] { return playSelection(); },
		[=](std::vector<uint64_t> ids) { markTracks(std::move(ids)); });
	_list->setKeyHandler([=](QKeyEvent *event) {
		if (event->modifiers() & ~Qt::KeypadModifier) return false;
		const auto key = event->key();
		if (current() && SeekMusicList(&session(), key, kListSeekSeconds)) return true;
		if (key != Qt::Key_Home && key != Qt::Key_End) return false;
		navigate(key == Qt::Key_Home ? TrackListAction::First : TrackListAction::Last, 1);
		return true;
	});
	_list->setCopyOrgLinkAction(crl::guard(this, [=](uint64_t id) { copyOrgLink(id); }));
	_list->setContextActions([=](not_null<Ui::PopupMenu*> menu, uint64_t id) {
		fillTrackActions(menu, id);
	});
	_list->navigationEvents() | rpl::on_next([=] {
		if (_list->selectedDocument()) _snapshotHeld = true;
	}, lifetime());
	_more = addAction(tr::lng_purple_music_more(),
		st::defaultLightButton, style::al_right, [=] { read(CatalogRead::Append); });
	auto summary = rpl::combine(
		_selectionCount.value(),
		_hiddenSelectionCount.value(),
		[](int count, int hidden) {
			return hidden ? u"%1 marked · %2 hidden"_q.arg(count).arg(hidden)
				: count ? u"%1 marked"_q.arg(count) : QString();
		});
	_playChosen = _content->add(MakeMusicSelectionBar(_content, std::move(summary), {
		.play = [=] { playSelection(); },
		.queue = [=] { if (!_selection.empty()) act(MusicTrackAction::Queue, _selection.front().document); },
		.add = [=] { if (!_selection.empty()) act(MusicTrackAction::AddToPlaylist, _selection.front().document); },
		.forward = [=] { if (!_selection.empty()) act(MusicTrackAction::Forward, _selection.front().document); },
		.more = [=] { _list->showActions(); },
		.clear = [=] { _selection.clear(); updateSelection(); },
	}, keys), st::purpleMusicActionMargin);
	_more->hide(anim::type::instant);
	_status->hide(anim::type::instant);
	widthValue() | rpl::on_next([=](int width) {
		const auto contentWidth = std::min(width, st::purpleMusicMaxWidth);
		_content->resizeToWidth(contentWidth);
		_content->move((width - contentWidth) / 2, 0);
	}, lifetime());
	heightValue() | rpl::on_next([=] { updateListHeight(); }, lifetime());
	_content->heightValue() | rpl::on_next([=] { updateListHeight(); }, lifetime());
	_search->changes() | rpl::on_next([=] {
		const auto query = _search->getLastText().trimmed();
		if (_displayedSearch.isEmpty() && !query.isEmpty() && !_restoreUnfiltered) {
			_unfilteredCursor = _list->selectedDocument();
			_unfilteredTop = _list->scrollTop();
			_restoreUnfiltered = true;
		}
		++_query;
		_reading = false;
		_transientNotice.clear();
		if (query != _displayedSearch) {
			_more->hide(anim::type::instant);
			_readTimer.callOnce(kRefreshDelay);
		} else {
			_more->toggle(_moreAvailable, anim::type::instant);
			if (query.isEmpty()) _restoreUnfiltered = false;
		}
		updateStatus();
	}, lifetime());
	_search->submits() | rpl::on_next([=] {
		AcceptMusicFilter(controller->window().widget());
		_list->focusSelected();
	}, lifetime());
	MusicScanChanges(session()) | rpl::on_next([=](bool page) {
		syncScan();
		if (page && _scope && !_snapshotHeld && !_readTimer.isActive()) {
			_readTimer.callOnce(kRefreshDelay);
		}
	}, lifetime());
	MusicIndexArrivals(&session()) | rpl::on_next([=] {
		if (_scope && !_snapshotHeld && !_readTimer.isActive()) {
			_readTimer.callOnce(kRefreshDelay);
		}
	}, lifetime());
	const auto player = Media::Player::instance();
	player->trackChanged() | rpl::on_next([=](AudioMsgId::Type type) {
		if (type != AudioMsgId::Type::Song) return;
		if (base::take(_loadingDocument)) _resolver.reset();
		updatePlayback();
	}, lifetime());
	player->updatedNotifier() | rpl::on_next([=](const Media::Player::TrackState &state) {
		if (state.id.type() == AudioMsgId::Type::Song) updatePlayback();
	}, lifetime());
	player->stops(AudioMsgId::Type::Song) | rpl::on_next([=] {
		updatePlayback();
	}, lifetime());
	refresh();
	syncScan();
}

bool MusicSection::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &) {
	if (!dynamic_cast<MusicMemento*>(memento.get())) return false;
	refresh();
	doSetInnerFocus();
	_search->selectAll();
	return true;
}

std::shared_ptr<Window::SectionMemento> MusicSection::createMemento() {
	return std::make_shared<MusicMemento>();
}

void MusicSection::doSetInnerFocus() {
	if (ModalKeysInNormal(controller()->window().widget())) {
		if (_list) _list->focusSelected();
		else setFocus();
	} else {
		_search->setFocusFast();
	}
}

void MusicSection::keyPressEvent(QKeyEvent *event) {
	if (!event->modifiers() && !isHidden() && current()) {
		if (_list && event->key() == Qt::Key_Down
			&& _search->rawTextEdit()->hasFocus()
			&& !_reading
			&& _displayedSearch == _search->getLastText().trimmed()
			&& _list->selectedDocument()
			&& rosterCurrent()) {
			const auto layout = _search->textCursor().block().layout();
			if (!layout || layout->preeditAreaText().isEmpty()) {
				event->accept();
				_list->focusSelected();
				return;
			}
		}
		if (event->key() == Qt::Key_Escape
			&& ModalKeysInNormal(controller()->window().widget())) {
			event->accept();
			if (_list && _list->cancelRangeMark()) {
				return;
			} else if (!_selection.empty()) {
				_selection.clear();
				updateSelection();
			} else {
				controller()->showBackFromStack();
			}
			return;
		}
	}
	Window::SectionWidget::keyPressEvent(event);
}

QRect MusicSection::floatPlayerAvailableRect() {
	return QRect(mapToGlobal(QPoint()), size());
}

bool MusicSection::floatPlayerHandleWheelEvent(QEvent *) {
	return false;
}

void MusicSection::paintEvent(QPaintEvent *event) {
	if (animatingShow()) {
		Window::SectionWidget::paintEvent(event);
		return;
	}
	auto painter = QPainter(this);
	painter.fillRect(event->rect(), st::boxBg->c);
}

void MusicSection::showMenu(
		not_null<Ui::IconButton*> button,
		std::optional<QString> playlistShortcut) {
	if (!current()) return;
	_menu = base::make_unique_q<Ui::PopupMenu>(this, st::defaultPopupMenu);
	if (playlistShortcut) {
		auto label = tr::lng_purple_playlists_title(tr::now);
		if (!playlistShortcut->isEmpty()) label += u'\t' + *playlistShortcut;
		_menu->addAction(label, [=] { ShowPlaylistsBox(controller()); });
	}
	_menu->addAction(tr::lng_purple_music_source(tr::now), [=] {
		ChooseMusicSourceFolder(controller());
	});
	_menu->addAction(tr::lng_purple_music_excluded_title(tr::now), [=] {
		ShowMusicExcludedChats(controller());
	});
	_menu->addAction(tr::lng_purple_music_refresh(tr::now), [=] { refresh(true); });
	_menu->popup(button->mapToGlobal(QPoint(0, button->height())));
}

bool MusicSection::allowsModalKeys(QWidget *focus) const {
	if (!current() || !isVisible() || (focus != this && !isAncestorOf(focus))) return false;
	const auto layout = _search->textCursor().block().layout();
	return (!_search->rawTextEdit()->hasFocus()
		|| !layout
		|| layout->preeditAreaText().isEmpty());
}

bool MusicSection::searchContains(QWidget *widget) const {
	return widget && (widget == _search.get() || _search->isAncestorOf(widget));
}

void MusicSection::focusSearch(bool search) {
	if (!current() || !isVisible()) return;
	if (search) {
		_search->setFocusFast();
	} else if (searchContains(QApplication::focusWidget())) {
		_search->setText(QString());
		if (_list) _list->focusSelected();
		else setFocus();
	}
}

void MusicSection::navigate(TrackListAction action, int repeat) {
	if (!_list) return;
	if (!_reading && _tail && action == TrackListAction::First) {
		read(CatalogRead::Reload);
		return;
	} else if (!_reading && _moreAvailable && action == TrackListAction::Last) {
		read(CatalogRead::Tail);
		return;
	}
	_snapshotHeld = true;
	_list->navigate(action, repeat);
}

bool MusicSection::current() const {
	return MusicWindowCurrent(controller());
}

FilterId MusicSection::folder() const {
	return MusicSourceFolder(&session());
}

bool MusicSection::inRoster(quint64 peer) const {
	return ranges::contains(_peers, peer);
}

bool MusicSection::rosterCurrent() const {
	if (!current() || folder() != _folder) return false;
	auto &data = session().data();
	const auto &filters = data.chatsFilters().list();
	const auto filter = std::ranges::find(filters, _folder, &Data::ChatFilter::id);
	if (filter == filters.end()) return false;
	const auto peers = CaptureMusicSourceRoster(data, *filter);
	return peers && *peers == _peers;
}

void MusicSection::reset(bool keepRows) {
	++_route;
	++_query;
	_readTimer.cancel();
	_scope.reset();
	_resolver.reset();
	_loadingDocument = 0;
	updatePlayback();
	_bookmarkResolver.reset();
	_actionResolver.reset();
	_savingSelection = false;
	_cursor.reset();
	_reading = false;
	_snapshotHeld = false;
	_moreAvailable = false;
	_tail = false;
	_indexError.clear();
	_transientNotice.clear();
	if (keepRows) {
		_more->hide(anim::type::instant);
	} else {
		_rows.clear();
		_displayedSearch.clear();
		_selection.clear();
		_totalIndexedTracks = 0;
		render();
	}
}

void MusicSection::refresh(bool force) {
	if (current() && !_savingSelection) RefreshMusicScan(session(), force);
}

void MusicSection::syncScan() {
	const auto &state = MusicScan(session());
	if (_scanRoute != state.route) {
		_scanRoute = state.route;
		const auto keep = current() && _folder == state.folder && _peers == state.peers;
		_folder = state.folder;
		_peers = state.peers;
		reset(keep);
	}
	if (current() && !_scope && state.scope) {
		_scope = state.scope;
		read(CatalogRead::Reload);
	} else {
		updateStatus();
	}
}

void MusicSection::read(CatalogRead mode) {
	const auto append = mode == CatalogRead::Append;
	const auto tail = mode == CatalogRead::Tail;
	const auto text = _search->getLastText().trimmed();
	if (!current() || !_scope || folder() != _folder
		|| (append && (!_moreAvailable || _reading || text != _displayedSearch))
		|| (mode == CatalogRead::Scan && _snapshotHeld)) {
		return;
	}
	if (!rosterCurrent()) {
		refresh();
		return;
	}
	const auto query = ++_query;
	if (mode != CatalogRead::Scan) _snapshotHeld = append || tail;
	_reading = true;
	updateStatus();
	ReadMusicIndexPage(&session(), *_scope, text,
		_peers, append ? _cursor : std::nullopt, tail,
		crl::guard(this, [=](MusicIndexPageResult result) {
			if (query != _query || !current() || folder() != _folder) return;
			_reading = false;
			if (!rosterCurrent()) {
				refresh();
				return;
			}
			if (mode == CatalogRead::Scan && _snapshotHeld) return;
			if (!result.ok) {
				_indexError = result.error.isEmpty()
					? u"could not read local index"_q
					: result.error;
				updateStatus();
				return;
			}
			_indexError.clear();
			_totalIndexedTracks = result.totalTracks;
			if (!append) {
				_rows.clear();
				_cursor.reset();
			}
			_displayedSearch = text;
			_tail = tail;
			_moreAvailable = !tail && result.rows.size() == kSearchPageSize;
			if (!result.rows.empty()) {
				const auto &last = result.rows.back();
				_cursor = MusicIndexCursor{ last.postedAt, last.document };
				for (auto &entry : result.rows) {
					if (std::ranges::find(_rows, entry.document, &MusicIndexEntry::document)
						== _rows.end()) {
						_rows.push_back(std::move(entry));
					}
				}
			}
			render();
			if (tail) _list->navigate(TrackListAction::Last);
		}));
}

void MusicSection::render() {
	const auto restore = _displayedSearch.isEmpty()
		&& _search->getLastText().trimmed().isEmpty() && base::take(_restoreUnfiltered);
	const auto selected = restore ? _unfilteredCursor : _list->selectedDocument();
	const auto top = restore ? _unfilteredTop : _list->scrollTop();
	_more->toggle(current() && _moreAvailable, anim::type::instant);
	auto rows = std::vector<PlaylistSongListRow>();
	const auto showSource = std::ranges::any_of(_rows, [&](const MusicIndexEntry &track) {
		return track.peer != _rows.front().peer;
	});
	for (const auto &track : _rows) {
		if (!current() || !inRoster(track.peer)) continue;
		const auto peer = showSource
			? session().data().peerLoaded(PeerId(uint64(track.peer)))
			: nullptr;
		rows.push_back({
			.documentId = track.document,
			.title = track.title,
			.performer = track.performer,
			.duration = Ui::FormatDurationText(track.duration),
			.message = FullMsgId(PeerId(uint64(track.peer)), MsgId(track.message)),
			.audioDocument = track.document,
			.source = peer ? peer->name() : QString(),
		});
	}
	_list->setRows(std::move(rows), selected, top);
	updateSelection();
	updatePlayback();
	updateStatus();
	if (hasFocus()) _list->focusSelected();
}

void MusicSection::updateListHeight() {
	if (!_list) return;
	_list->setViewportLimit(std::max(1, height() - _list->y()
		- (_more ? _more->height() : 0) - (_playChosen ? _playChosen->height() : 0)));
}

void MusicSection::setStatus(const QString &text) {
	_status->entity()->setText(text);
	_status->toggle(!text.isEmpty(), anim::type::instant);
}

void MusicSection::updateStatus() {
	if (!current()) {
		_progress->hide();
		setStatus({});
		return;
	}
	auto snapshot = MusicScan(session()).diagnostics;
	if (!_indexError.isEmpty()) snapshot.indexError = _indexError;
	snapshot.reading = _reading;
	snapshot.displayedTracks = int(_rows.size());
	snapshot.totalIndexedTracks = _totalIndexedTracks;
	snapshot.searchQuery = _displayedSearch.isEmpty()
		? _search->getLastText().trimmed()
		: _displayedSearch;
	snapshot.transientNotice = _transientNotice;
	_progress->setVisible(snapshot.scanning);
	_progress->setAccessibleDescription(DescribeMusicState(snapshot));
	_progress->update();
	setStatus(MusicStatusText(snapshot));
}

void MusicSection::toggleTrack(quint64 documentId) {
	if (_savingSelection || _displayedSearch != _search->getLastText().trimmed()
		|| !rosterCurrent()) {
		return;
	}
	_snapshotHeld = true;
	const auto selected = std::ranges::find(_selection, documentId, &MusicIndexEntry::document);
	if (selected != _selection.end()) {
		_selection.erase(selected);
	} else {
		const auto row = std::ranges::find(_rows, documentId, &MusicIndexEntry::document);
		if (row != _rows.end() && inRoster(row->peer)) {
			_selection.push_back(*row);
		}
	}
	updateSelection();
}

void MusicSection::markTracks(std::vector<uint64_t> ids) {
	if (_savingSelection || !rosterCurrent()
		|| _displayedSearch != _search->getLastText().trimmed()) {
		return;
	}
	_snapshotHeld = true;
	const auto keys = std::set<uint64_t>(ids.begin(), ids.end());
	for (const auto &row : _rows) {
		if (keys.contains(row.document)) _selection.push_back(row);
	}
	updateSelection();
}

void MusicSection::updateSelection() {
	auto visible = std::set<uint64_t>();
	for (const auto &row : _rows) visible.insert(row.document);
	_selectionCount = int(_selection.size());
	_hiddenSelectionCount = int(std::ranges::count_if(_selection, [&](const auto &entry) {
		return !visible.contains(entry.document);
	}));
	_playChosen->setEnabled(!_savingSelection);
	if (_list) {
		auto chosen = std::set<uint64_t>();
		for (const auto &entry : _selection) chosen.insert(entry.document);
		_list->setChosenSongs(std::move(chosen));
	}
	updateListHeight();
}

void MusicSection::updatePlayback() {
	if (!_list) return;
	const auto state = Media::Player::instance()->getState(AudioMsgId::Type::Song);
	const auto document = state.id.audio();
	auto id = quint64(0);
	auto playback = MusicRowPlayback::Idle;
	if (document && &document->session() == &session()
		&& !Media::Player::IsStoppedOrStopping(state.state)) {
		id = document->id;
		playback = Media::Player::IsPausedOrPausing(state.state)
			? MusicRowPlayback::Paused
			: (state.waitingForData || state.state == Media::Player::State::Starting)
			? MusicRowPlayback::Loading
			: MusicRowPlayback::Playing;
	}
	_list->setMusicPlayback(id, playback, _loadingDocument);
}

bool MusicSection::playSelection(bool visibleOnly) {
	if (_selection.empty()) return false;
	if (_savingSelection) return true;
	if (!rosterCurrent()) {
		refresh();
		return true;
	}
	auto tracks = std::vector<MusicIndexEntry>();
	auto marked = std::set<uint64_t>();
	for (const auto &entry : _selection) marked.insert(entry.document);
	for (const auto &entry : _rows) {
		if (inRoster(entry.peer) && marked.contains(entry.document)) {
			tracks.push_back(entry);
		}
	}
	if (tracks.empty() || (!visibleOnly && tracks.size() != _selection.size())
		|| _displayedSearch != _search->getLastText().trimmed()) {
		_transientNotice = u"Clear the filter or clear hidden marks to play the selection."_q;
		updateStatus();
		return true;
	}
	auto requests = std::vector<PlaylistResolveSong>();
	requests.reserve(tracks.size());
	for (const auto &entry : tracks) requests.push_back(resolveSong(entry));
	_savingSelection = true;
	_loadingDocument = 0;
	updatePlayback();
	updateSelection();
	_transientNotice = tr::lng_purple_playlists_resolving(tr::now);
	updateStatus();
	const auto route = _route;
	_resolver = std::make_unique<DesktopPlaylistResolver>(
		&session(), std::move(requests),
		crl::guard(this, [=](std::vector<PlaylistSongResolution> result) {
			if (_route != route) return;
			if (!rosterCurrent() || result.size() != tracks.size()
				|| !std::ranges::all_of(result, [](const auto &entry) {
					return entry.status == PlaylistSongStatus::Ready;
				})) {
				_savingSelection = false;
				updateSelection();
				_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
				updateStatus();
				return;
			}
			saveSelection(tracks, visibleOnly);
		}));
	_resolver->start();
	return true;
}

void MusicSection::saveSelection(
		const std::vector<MusicIndexEntry> &tracks,
		bool visibleOnly) {
	auto songs = std::vector<PlaylistAddSongInput>();
	songs.reserve(tracks.size());
	for (const auto &entry : tracks) {
		const auto captured = captureTrack(entry);
		if (!captured) {
			_savingSelection = false;
			updateSelection();
			_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
			updateStatus();
			return;
		}
		songs.push_back(*captured);
	}
	if (tracks.size() == 1) {
		_savingSelection = false;
		if (!visibleOnly) _selection.clear();
		updateSelection();
		_transientNotice.clear();
		updateStatus();
		playResolved(tracks.front());
		return;
	}
	_transientNotice = tr::lng_purple_playlists_saving(tr::now);
	updateStatus();
	auto entropy = QByteArray(kPlaylistIdEntropyBytes, char(0));
	base::RandomFill(entropy.data(), entropy.size());
	const auto route = _route;
	EditAccountPlaylists(&session(), {
		.kind = PlaylistAccountEditKind::CreateHyper,
		.entropy = std::move(entropy),
		.songs = std::move(songs),
		.nowMs = uint64_t(QDateTime::currentMSecsSinceEpoch()),
	}, crl::guard(this, [=](PlaylistAccountResult result) {
		if (_route != route) return;
		_savingSelection = false;
		if (result && result.edit && rosterCurrent()
			&& std::ranges::all_of(tracks, [=](const auto &entry) { return bool(captureTrack(entry)); })) {
			if (!visibleOnly) _selection.clear();
			_transientNotice.clear();
			updateStatus();
			updateSelection();
			PlayAccountPlaylist(&session(), result.edit->playlistId, tracks.front().document);
			return;
		}
		_transientNotice = result
			? tr::lng_purple_music_track_unavailable(tr::now)
			: tr::lng_purple_playlists_write_failed(tr::now);
		updateStatus();
		updateSelection();
	}));
}

void MusicSection::play(quint64 documentId) {
	if (_savingSelection) return;
	if (_displayedSearch != _search->getLastText().trimmed()) return;
	if (!rosterCurrent()) {
		refresh();
		return;
	}
	const auto row = std::ranges::find(_rows, documentId, &MusicIndexEntry::document);
	if (row == _rows.end() || !inRoster(row->peer)) return;
	const auto entry = *row;
	if (captureTrack(entry)) {
		_resolver.reset();
		_loadingDocument = 0;
		playResolved(entry);
		return;
	}
	const auto route = _route;
	_loadingDocument = documentId;
	updatePlayback();
	_resolver = std::make_unique<DesktopPlaylistResolver>(
		&session(), std::vector{ resolveSong(entry) }, crl::guard(this, [=](auto results) {
			if (_route != route) return;
			_loadingDocument = 0;
			updatePlayback();
			if (!rosterCurrent()) return;
			if (results.size() == 1 && results.front().status == PlaylistSongStatus::Ready) {
				playResolved(entry);
			} else {
				_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
				updateStatus();
			}
		}));
	_resolver->start();
}

void MusicSection::copyOrgLink(quint64 documentId) {
	if (!rosterCurrent() || !isVisible()
		|| _displayedSearch != _search->getLastText().trimmed()) return;
	const auto row = std::ranges::find(_rows, documentId, &MusicIndexEntry::document);
	if (row == _rows.end() || !inRoster(row->peer)) return;
	_snapshotHeld = true;
	const auto entry = *row;
	const auto route = _route;
	_bookmarkResolver = std::make_unique<DesktopPlaylistResolver>(
		&session(), std::vector{ resolveSong(entry) }, crl::guard(this, [=](auto results) {
			if (_route != route || !rosterCurrent() || !isVisible()
				|| Core::App().activeWindow() != &controller()->window()
				|| QApplication::applicationState() != Qt::ApplicationActive) {
				return;
			}
			const auto source = PlaylistMessage{
				FullMsgId(PeerId(uint64(entry.peer)), MsgId(entry.message)), entry.document,
			};
			const auto item = session().data().message(source.id);
			const auto bookmark = (results.size() == 1
					&& results.front().status == PlaylistSongStatus::Ready
					&& inRoster(entry.peer) && item
					&& (CopyRestrictionsDisabled() || item->allowsForward()))
				? CaptureMusicBookmark(&session(), source)
				: std::nullopt;
			const auto weakSelf = QPointer<QWidget>(this);
			if (bookmark) {
				QGuiApplication::clipboard()->setText(MusicBookmarkOrgLink(*bookmark));
				const auto msg = tr::lng_username_copied(tr::now);
				ShowPurpleAck({
					.session = &session(),
					.scope = u"Music"_q,
					.text = msg,
					.severity = ModalNotices::NoticeSeverity::Info,
					.fallbackToast = [=] { if (weakSelf) { Ui::Toast::Show(weakSelf.data(), msg); } },
				});
			} else {
				const auto msg = tr::lng_purple_music_track_unavailable(tr::now);
				ShowPurpleAck({
					.session = &session(),
					.scope = u"Music"_q,
					.text = msg,
					.severity = ModalNotices::NoticeSeverity::Error,
					.fallbackToast = [=] { if (weakSelf) { Ui::Toast::Show(weakSelf.data(), msg); } },
				});
			}
		}));
	_bookmarkResolver->start();
}

void MusicSection::fillTrackActions(not_null<Ui::PopupMenu*> menu, uint64_t key) {
	menu->addAction(tr::lng_purple_playlists_play(tr::now), [=] { play(key); });
	menu->addAction(u"Add to queue"_q, [=] { act(MusicTrackAction::Queue, key); });
	menu->addAction(tr::lng_context_forward_msg(tr::now), [=] { act(MusicTrackAction::Forward, key); });
	menu->addAction(tr::lng_context_to_msg(tr::now), [=] { act(MusicTrackAction::GoTo, key); });
	menu->addAction(tr::lng_purple_playlists_add(tr::now),
		[=] { act(MusicTrackAction::AddToPlaylist, key); });
	menu->addAction(tr::lng_purple_liked_toggle(tr::now),
		[=] { act(MusicTrackAction::ToggleLiked, key); });
	menu->addAction(tr::lng_context_copy_link(tr::now),
		[=] { act(MusicTrackAction::CopyMessageLink, key); });
	if (const auto row = std::ranges::find(_rows, key, &MusicIndexEntry::document)
		; row != _rows.end()) {
		const auto peer = session().data().peer(PeerId(uint64(row->peer)));
		menu->addAction(tr::lng_purple_music_exclude_chat(tr::now, lt_chat, peer->name()),
			[=] { act(MusicTrackAction::ExcludeChat, key); });
	}
	if (!_selection.empty()) {
		menu->addAction(u"Clear marks"_q, [=] {
			_selection.clear();
			updateSelection();
		});
	}
	if (_hiddenSelectionCount.current()) {
		if (_hiddenSelectionCount.current() < _selectionCount.current()) {
			menu->addAction(u"Play visible marks"_q, [=] { playSelection(true); });
		}
		menu->addAction(u"Clear hidden marks"_q, [=] {
			std::erase_if(_selection, [=](const MusicIndexEntry &entry) {
				return std::ranges::find(_rows, entry.document, &MusicIndexEntry::document)
					== _rows.end();
			});
			updateSelection();
		});
	}
}

void MusicSection::act(MusicTrackAction action, uint64_t key) {
	if (!_list || !rosterCurrent()
		|| _displayedSearch != _search->getLastText().trimmed()) {
		return;
	}
	if (action == MusicTrackAction::Menu) {
		_list->showActions();
		return;
	} else if (action == MusicTrackAction::ExcludedChats) {
		ShowMusicExcludedChats(controller());
		return;
	}
	if (action == MusicTrackAction::ToggleLiked && !_selection.empty()) {
		// Marks win over the cursor; with neither, like the playing song.
		key = _selection.front().document;
	}
	if (!key) key = _list->selectedDocument();
	if (!key && action == MusicTrackAction::ToggleLiked) {
		ToggleLikedNowPlaying(controller());
		return;
	}
	if (action == MusicTrackAction::ExcludeChat) {
		const auto row = std::ranges::find(_rows, key, &MusicIndexEntry::document);
		if (row != _rows.end()) ConfirmMusicChatExclusion(controller(), row->peer);
		return;
	}
	if ((action == MusicTrackAction::GoTo || action == MusicTrackAction::CopyMessageLink)
		&& _selection.size() > 1
		&& std::ranges::find(_selection, key, &MusicIndexEntry::document) != _selection.end()) {
		_transientNotice = u"Choose one track for this action."_q;
		updateStatus();
		return;
	}
	const auto group = (action == MusicTrackAction::Forward
		|| action == MusicTrackAction::Queue || action == MusicTrackAction::AddToPlaylist
		|| action == MusicTrackAction::ToggleLiked)
		&& std::ranges::find(_selection, key, &MusicIndexEntry::document) != _selection.end();
	auto entries = std::vector<MusicIndexEntry>();
	for (const auto &row : _rows) {
		if (row.document == key || (group
			&& std::ranges::find(_selection, row.document, &MusicIndexEntry::document)
				!= _selection.end())) {
			entries.push_back(row);
		}
	}
	if (group && entries.size() != _selection.size()) {
		_transientNotice = u"Clear the filter or clear hidden marks first."_q;
		updateStatus();
		return;
	}
	if (entries.empty()) return;
	auto requests = std::vector<PlaylistResolveSong>();
	for (const auto &entry : entries) requests.push_back(resolveSong(entry));
	const auto route = _route;
	const auto query = _query;
	_actionResolver = std::make_unique<DesktopPlaylistResolver>(
		&session(), std::move(requests), crl::guard(this, [=](auto results) {
			if (route != _route || query != _query || !rosterCurrent()) return;
			auto messages = std::vector<PlaylistMessage>();
			for (const auto &entry : entries) {
				if (!captureTrack(entry)) break;
				messages.push_back({
					FullMsgId(PeerId(uint64(entry.peer)), MsgId(entry.message)), entry.document,
				});
			}
			if (messages.size() != entries.size() || results.size() != entries.size()) {
				_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
				updateStatus();
				return;
			}
			performTrackAction(action, messages);
		}));
	_actionResolver->start();
}

void MusicSection::performTrackAction(
		MusicTrackAction action,
		const std::vector<PlaylistMessage> &messages) {
	switch (action) {
	case MusicTrackAction::AddToPlaylist:
		ShowPlaylistPicker(controller(), messages);
		return;
	case MusicTrackAction::ToggleLiked:
		ToggleLikedTracks(controller(), messages);
		return;
	case MusicTrackAction::Queue:
		_transientNotice = AppendAccountMusicQueue(&session(), messages)
			? u"Added to the playback queue."_q
			: tr::lng_purple_music_track_unavailable(tr::now);
		break;
	case MusicTrackAction::Forward: {
		auto items = MessageIdsList();
		for (const auto &message : messages) {
			const auto source = session().data().message(message.id);
			if (!source || !source->allowsForward()) break;
			items.push_back(message.id);
		}
		if (items.size() == messages.size()) {
			if (Window::ShowForwardMessagesBox(controller(), std::move(items))) return;
		}
		_transientNotice = u"Some of these tracks cannot be forwarded."_q;
	} break;
	case MusicTrackAction::GoTo:
		if (const auto source = session().data().message(messages.front().id)) {
			controller()->showMessage(source, Window::SectionShow::Way::Forward);
			return;
		}
		_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
		break;
	case MusicTrackAction::CopyMessageLink:
		if (const auto source = session().data().message(messages.front().id);
			source && source->hasDirectLink() && !IsAnchoredEphemeral(source)) {
			HistoryView::CopyPostLink(controller(), source->fullId(), HistoryView::Context::History);
			return;
		}
		_transientNotice = u"No message link is available for this track."_q;
		break;
	case MusicTrackAction::Menu:
	case MusicTrackAction::ExcludeChat:
	case MusicTrackAction::ExcludedChats:
		return;
	}
	updateStatus();
}

PlaylistResolveSong MusicSection::resolveSong(const MusicIndexEntry &entry) const {
	const auto peer = session().data().peer(PeerId(uint64(entry.peer)));
	const auto token = peer->isSelf()
		? PeerToken{ PeerTokenKind::Self, 0 }
		: peerIsUser(peer->id)
		? PeerToken{ PeerTokenKind::User, peerToUser(peer->id).bare }
		: peerIsChat(peer->id)
		? PeerToken{ PeerTokenKind::Chat, peerToChat(peer->id).bare }
		: PeerToken{ PeerTokenKind::Channel, peerToChannel(peer->id).bare };
	return {
		.documentId = entry.document,
		.source = {
			.peer = token,
			.msg = int32_t(entry.message),
			.username = peer->isChannel() ? peer->username() : QString(),
			.since = kMinimumPlaylistStamp,
		},
	};
}

std::optional<PlaylistAddSongInput> MusicSection::captureTrack(
		const MusicIndexEntry &entry) const {
	const auto id = FullMsgId(PeerId(uint64(entry.peer)), MsgId(entry.message));
	return inRoster(entry.peer)
		? CapturePlaylistSong(&session(), { id, entry.document })
		: std::nullopt;
}

void MusicSection::playResolved(const MusicIndexEntry &entry) {
	const auto id = FullMsgId(PeerId(uint64(entry.peer)), MsgId(entry.message));
	const auto item = session().data().message(id);
	if (!item || !captureTrack(entry)) {
		_transientNotice = tr::lng_purple_music_track_unavailable(tr::now);
		updateStatus();
		return;
	}
	_transientNotice.clear();
	updateStatus();
	const auto player = Media::Player::instance();
	const auto state = player->getState(AudioMsgId::Type::Song);
	const auto document = item->media()->document();
	if (state.id.audio() == document && !Media::Player::IsStoppedOrStopping(state.state)) {
		if (Media::Player::IsPausedOrPausing(state.state)) player->play(AudioMsgId::Type::Song);
	} else {
		player->play(AudioMsgId(document, id));
	}
	updatePlayback();
}

MusicSection *MusicForWidget(
		not_null<Window::SessionController*> controller,
		QWidget *focus) {
	for (auto widget = focus; widget; widget = widget->parentWidget()) {
		if (const auto music = dynamic_cast<MusicSection*>(widget)) {
			return music->controller() == controller ? music : nullptr;
		}
	}
	return nullptr;
}

} // namespace

void AddMusicMenuRow(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller) {
	const auto row = menu->add(::Settings::CreateButtonWithIcon(menu,
		tr::lng_purple_music_title(), st::mainMenuButton, { &st::menuIconFile }));
	row->setClickedCallback([weak = base::make_weak(controller.get())] {
		if (const auto controller = weak.get()) {
			ShowMusicSection(controller);
		}
	});
}

bool ShowMusicSection(not_null<Window::SessionController*> controller) {
	if (!MusicWindowCurrent(controller)) return false;
	controller->showSection(std::make_shared<MusicMemento>());
	return true;
}

bool SeekMusicList(not_null<Main::Session*> session, int key, int seconds) {
	if (!ModalKeysEnabled() || MusicTiles()
		|| (key != Qt::Key_Left && key != Qt::Key_Right)) {
		return false;
	}
	const auto song = Media::Player::instance()->current(AudioMsgId::Type::Song);
	if (song.audio() && &song.audio()->session() == session.get()) {
		SeekBy(AudioMsgId::Type::Song, key == Qt::Key_Left ? -1 : 1, seconds);
	}
	return true;
}

bool MusicAllowsModalKeys(
		not_null<Window::SessionController*> controller,
		not_null<QWidget*> focus) {
	const auto music = MusicForWidget(controller, focus);
	return music && music->allowsModalKeys(focus);
}

bool MusicSearchContains(
		not_null<Window::SessionController*> controller,
		QWidget *focus) {
	const auto music = MusicForWidget(controller, focus);
	return music && music->searchContains(focus);
}

void FocusMusicSearch(
		not_null<Window::SessionController*> controller,
		QWidget *focus,
		bool search) {
	if (const auto music = MusicForWidget(controller, focus)) {
		music->focusSearch(search);
	}
}

void NavigateMusic(
		not_null<Window::SessionController*> controller,
		QWidget *focus,
		TrackListAction action,
		int repeat) {
	if (const auto music = MusicForWidget(controller, focus)) {
		music->navigate(action, repeat);
	}
}

void ActOnMusic(
		not_null<Window::SessionController*> controller,
		QWidget *focus,
		MusicTrackAction action) {
	if (const auto music = MusicForWidget(controller, focus)) music->act(action);
}

bool ToggleMusicSection(not_null<Window::SessionController*> controller) {
	if (!MusicWindowCurrent(controller)) return false;
	for (const auto child : controller->content()->children()) {
		if (const auto music = dynamic_cast<MusicSection*>(child);
			music && music->isVisible()) {
			controller->showBackFromStack();
			return true;
		}
	}
	return ShowMusicSection(controller);
}

void UpdateMusicSidebar(QWidget *widget, bool suppress, bool restore) {
	if (!widget) return;
	const auto hiddenByMusic = widget->property("purpleMusicHidden").toBool();
	if (suppress && !widget->isHidden()) {
		widget->setProperty("purpleMusicHidden", true);
		widget->hide();
	} else if (!suppress && hiddenByMusic && restore) {
		widget->setProperty("purpleMusicHidden", QVariant());
		widget->show();
	}
}

bool MusicHidesChats(const Window::SectionWidget *section) {
	return MusicHidesInfo(section) && MusicHideChatsCurrent();
}

bool MusicHidesInfo(const Window::SectionWidget *section) {
	return dynamic_cast<const MusicSection*>(section) != nullptr;
}

bool MusicOwnsSongTransport(const Window::SectionWidget *section) {
	if (!MusicHidesInfo(section) || Core::App().passcodeLocked()) return false;
	const auto player = Media::Player::instance();
	const auto type = AudioMsgId::Type::Song;
	if (player->getActiveType() != type) return false;
	const auto state = player->getState(type);
	const auto document = state.id.audio();
	return document && &document->session() == &section->session()
		&& !Media::Player::IsStoppedOrStopping(state.state);
}

bool MusicHideChatsCurrent() {
	return !Core::App().settings().readPref<bool>(kHideChatsPref, false);
}

rpl::producer<bool> MusicHideChatsValue() {
	return rpl::single(MusicHideChatsCurrent()) | rpl::then(MusicHideChatsChanges.events());
}

void SetMusicHideChats(bool hide) {
	if (hide == MusicHideChatsCurrent()) return;
	Core::App().settings().writePref<bool>(kHideChatsPref, !hide);
	Core::App().saveSettingsDelayed();
	MusicHideChatsChanges.fire_copy(hide);
}

void ConfirmMusicChatExclusion(
		not_null<Window::SessionController*> controller,
		quint64 peerId) {
	if (!MusicWindowCurrent(controller)) return;
	const auto session = &controller->session();
	const auto name = session->data().peer(PeerId(uint64(peerId)))->name();
	const auto weak = base::make_weak(controller.get());
	controller->show(Ui::MakeConfirmBox({
		.text = tr::lng_purple_music_exclude_confirm(tr::now, lt_chat, name),
		.confirmed = [=](Fn<void()> close) {
			close();
			if (const auto window = weak.get(); window && MusicWindowCurrent(window)
				&& &window->session() == session) {
				SetMusicChatExcluded(session, peerId, true);
			}
		},
		.confirmText = tr::lng_purple_music_exclude(),
	}));
}

void ShowMusicExcludedChats(not_null<Window::SessionController*> controller) {
	if (!MusicWindowCurrent(controller)) return;
	const auto session = &controller->session();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_purple_music_excluded_title());
		box->setWidth(st::boxWideWidth);
		const auto excluded = MusicExcludedChats(session);
		if (excluded.empty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_purple_music_excluded_empty(),
				st::boxLabel));
		}
		for (const auto peerId : excluded) {
			const auto peer = session->data().peer(PeerId(uint64(peerId)));
			const auto state = box->lifetime().make_state<rpl::variable<QString>>(
				tr::lng_purple_music_include(tr::now));
			const auto button = ::Settings::AddButtonWithLabel(
				box->verticalLayout(),
				rpl::single(peer->name()),
				state->value(),
				st::settingsButtonNoIcon);
			button->setClickedCallback([=] {
				if (button->isDisabled()) return;
				SetMusicChatExcluded(session, peerId, false);
				button->setDisabled(true);
				*state = tr::lng_purple_music_included(
					tr::now,
					lt_chat,
					peer->name());
			});
		}
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ChooseMusicSourceFolder(not_null<Window::SessionController*> controller) {
	if (!MusicWindowCurrent(controller)) return;
	auto &session = controller->session();
	auto &filters = session.data().chatsFilters();
	if (!filters.loaded()) {
		filters.load();
		controller->show(Ui::MakeInformBox(tr::lng_contacts_loading(tr::now)));
		return;
	}
	auto ids = std::vector<FilterId>();
	auto labels = std::vector<QString>();
	for (const auto &filter : filters.list()) {
		if (filter.id() <= 0 || Data::IsPurpleView(filter.id())) continue;
		ids.push_back(filter.id());
		labels.push_back(filter.titleText().text);
	}
	if (ids.empty()) {
		controller->show(Ui::MakeInformBox(tr::lng_purple_music_no_folders(tr::now)));
		return;
	}
	const auto weak = base::make_weak(controller.get());
	const auto apply = [weak](FilterId id) {
		const auto window = weak.get();
		if (!window || !MusicWindowCurrent(window) || PrivacyScreenActiveAny()
			|| Core::App().activeWindow() != &window->window()) {
			return;
		}
		auto &session = window->session();
		const auto &filters = session.data().chatsFilters().list();
		if (std::ranges::find(filters, id, &Data::ChatFilter::id) != filters.end()) {
			SetMusicSourceFolder(&session, id);
			MusicFolderChanges.fire_copy(&session);
		}
	};
	if (ModalKeysEnabled()) {
		auto items = std::vector<ModalUi::PaletteItem>();
		items.reserve(ids.size());
		for (auto i = 0; i < int(ids.size()); ++i) {
			items.push_back({
				.actionId = i,
				.id = QString::number(i),
				.label = labels[i],
			});
		}
		const auto picker = std::make_shared<QPointer<Ui::LayerWidget>>();
		auto layer = ModalUi::CreateCommandPaletteLayer({
			.promptBadge = tr::lng_purple_music_source(tr::now),
			.placeholder = u"Filter folders"_q,
			.items = std::move(items),
			.onPick = [picker, ids, apply](int index, QString) {
				if (*picker && index >= 0 && index < int(ids.size())) {
					const auto id = ids[index];
					QTimer::singleShot(0, picker->data(), [picker, id, apply] {
						if (*picker) {
							(*picker)->closeLayer();
							apply(id);
						}
					});
				}
			},
		});
		*picker = layer.get();
		controller->window().showLayer(std::move(layer), Ui::LayerOption::KeepOther);
		return;
	}
	const auto folder = MusicSourceFolder(&session);
	const auto initial = std::ranges::find(ids, folder);
	const auto selected = initial != ids.end() ? int(initial - ids.begin()) : -1;
	controller->show(Box<Ui::GenericBox>([ids = std::move(ids),
			labels = std::move(labels), selected, apply](not_null<Ui::GenericBox*> box) {
		SingleChoiceBox(box, {
			.title = tr::lng_purple_music_source(),
			.options = labels,
			.initialSelection = selected,
			.callback = [ids, apply](int index) {
				if (index >= 0 && index < int(ids.size())) {
					apply(ids[index]);
				}
			},
		});
	}));
}

} // namespace Purple
