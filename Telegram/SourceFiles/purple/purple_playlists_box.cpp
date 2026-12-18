#include "purple/purple_playlists_box.h"

#include "base/event_filter.h"
#include "base/random.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "crl/crl_on_main.h"
#include "data/data_document.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "media/media_common.h"
#include "media/player/media_player_instance.h"
#include "purple/purple_config.h"
#include "purple/purple_music_section.h"
#include "purple/purple_notices.h"
#include "purple/purple_playlist_download_box.h"
#include "purple/purple_playlist_player.h"
#include "purple/purple_playlist_song_list.h"
#include "purple/purple_playlist_folders.h"
#include "purple/purple_playlists_list.h"
#include "purple/purple_playlists_service.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/format_values.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"

#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QTextEdit>

#include <algorithm>
#include <set>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Purple {
namespace {

class PlaylistView final : public base::has_weak_ptr {
public:
	PlaylistView(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		std::vector<PlaylistMessage> messages,
		QString playlistId = {},
		std::optional<uint64_t> focusedDocumentId = std::nullopt);
	void start();

private:
	[[nodiscard]] bool current() const;
	void load(bool recordUse = false);
	void receive(PlaylistAccountResult result, bool consumingUndo = false);
	void render();
	void renderLibrary();
	void renderDetail();
	[[nodiscard]] std::vector<PlaylistKeyRow> libraryRows() const;
	[[nodiscard]] std::vector<PlaylistKeyRow> detailActions() const;
	[[nodiscard]] std::vector<PlaylistKeyHint> libraryHints() const;
	void activate(const PlaylistKeyRow &row);
	void runAction(const QString &id);
	[[nodiscard]] bool libraryKey(not_null<QKeyEvent*> e);
	[[nodiscard]] bool detailKey(not_null<QKeyEvent*> e);
	void addHints(std::vector<PlaylistKeyHint> hints);
	void watchCursor(not_null<PlaylistKeyList*> list);
	void focusView();
	bool back();
	void confirmDelete(const QString &id, bool forever);
	void createNamed(const QString &title);
	void createLiked();
	void updateTitle();
	void showLibrary(bool deleted);
	void showFolder(QString folder);
	void nameFolder(QString folder);
	void movePlaylist(QString id = {});
	void showDetail(const QString &id);
	void name(bool rename, QString id = {});
	void edit(PlaylistAccountEdit request);
	void add(const QString &id);
	void play(std::optional<uint64_t> documentId = std::nullopt);
	void playbackChanged(PlaylistPlaybackStatus status);
	void updateSongPlayback();
	void reorder(std::vector<uint64_t> documentIds);
	void verifySelectedDownload();
	void label(rpl::producer<QString> text);

	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _window;
	base::weak_ptr<Main::Session> _session;
	AccountKey _account;
	std::optional<AccountRoutingSnapshot> _route;
	std::vector<PlaylistMessage> _messages;
	std::optional<PlaylistStoreRead> _snapshot;
	std::optional<PlaylistUndoRecord> _undo;
	PlaylistPlaybackStatus _playback;
	QPointer<PlaylistSongList> _songList;
	QPointer<PlaylistKeyList> _list;
	QPointer<PlaylistKeyList> _actions;
	QPointer<Ui::InputField> _filterField;
	QString _filterText;
	QString _cursorId;
	QString _playlistId;
	QString _folder;
	not_null<Ui::FlatLabel*> _status;
	not_null<Ui::FlatLabel*> _playbackLabel;
	not_null<Ui::VerticalLayout*> _rows;
	uint64_t _generation = 0;
	uint64_t _downloadGeneration = 0;
	std::set<uint64_t> _verifiedDownloads;
	uint64_t _selectedSong = 0;
	uint64_t _currentSong = 0;
	int _songScrollTop = 0;
	std::optional<uint64_t> _revealDocument;
	bool _deleted = false;
	bool _busy = false;
	bool _closed = false;

};

[[nodiscard]] QString PlaylistTitle(const QString &id, const QString &title) {
	return (id == LikedPlaylistId()) ? tr::lng_purple_liked(tr::now) : title;
}

[[nodiscard]] uint64_t Now() {
	return uint64_t(QDateTime::currentMSecsSinceEpoch());
}

[[nodiscard]] QByteArray Entropy() {
	auto bytes = QByteArray(kPlaylistIdEntropyBytes, char(0));
	base::RandomFill(bytes.data(), bytes.size());
	return bytes;
}

[[nodiscard]] QString StoreError(PlaylistStoreStatus status) {
	switch (status) {
	case PlaylistStoreStatus::NewerLibrary:
	case PlaylistStoreStatus::NewerState:
		return tr::lng_purple_playlists_newer(tr::now);
	case PlaylistStoreStatus::InvalidLibrary:
	case PlaylistStoreStatus::InvalidState:
		return tr::lng_purple_playlists_invalid(tr::now);
	case PlaylistStoreStatus::Busy:
		return tr::lng_purple_playlists_busy(tr::now);
	case PlaylistStoreStatus::Changed:
		return tr::lng_purple_playlists_changed(tr::now);
	default:
		return tr::lng_purple_playlists_write_failed(tr::now);
	}
}

[[nodiscard]] QString EditError(PlaylistEditError error) {
	switch (error) {
	case PlaylistEditError::InvalidTitle:
		return tr::lng_purple_playlists_bad_name(tr::now);
	case PlaylistEditError::LibraryFull:
		return tr::lng_purple_playlists_full(tr::now);
	case PlaylistEditError::UndoConflict:
		return tr::lng_purple_playlists_undo_conflict(tr::now);
	default:
		return tr::lng_purple_playlists_edit_failed(tr::now);
	}
}

[[nodiscard]] QString PlaybackText(const PlaylistPlaybackStatus &status) {
	if (status.problem != PlaylistPlaybackProblem::None) {
		switch (status.problem) {
		case PlaylistPlaybackProblem::UnsupportedMode:
			return tr::lng_purple_playlists_mode_unsupported(tr::now);
		case PlaylistPlaybackProblem::LibraryUnavailable:
			return tr::lng_purple_playlists_invalid(tr::now);
		case PlaylistPlaybackProblem::PlaylistUnavailable:
		case PlaylistPlaybackProblem::SelectedSongMissing:
			return tr::lng_purple_playlists_song_missing(tr::now);
		case PlaylistPlaybackProblem::SourceUnavailable:
			if (status.sourceStatus == PlaylistSongStatus::Deleted) {
				return tr::lng_purple_playlists_source_deleted(tr::now);
			} else if (status.sourceStatus == PlaylistSongStatus::NoAccess) {
				return tr::lng_purple_playlists_source_no_access(tr::now);
			} else if (status.sourceStatus == PlaylistSongStatus::Changed) {
				return tr::lng_purple_playlists_source_changed(tr::now);
			} else if (status.sourceStatus == PlaylistSongStatus::Restricted) {
				return tr::lng_purple_playlists_source_restricted(tr::now);
			}
			return tr::lng_purple_playlists_source_failed(tr::now);
		case PlaylistPlaybackProblem::TransientFailure:
			return tr::lng_purple_playlists_retry_required(tr::now);
		case PlaylistPlaybackProblem::PlaybackRejected:
			return tr::lng_purple_playlists_play_rejected(tr::now);
		case PlaylistPlaybackProblem::None: break;
		}
	}
	switch (status.phase) {
	case PlaylistPlaybackPhase::Loading:
	case PlaylistPlaybackPhase::Resolving:
		return tr::lng_purple_playlists_resolving(tr::now);
	case PlaylistPlaybackPhase::Playing:
		return status.sourceStatus == PlaylistSongStatus::EarlierCopy
			? tr::lng_purple_playlists_earlier_copy(tr::now)
			: tr::lng_purple_playlists_playing(tr::now);
	case PlaylistPlaybackPhase::RetryRequired:
		return tr::lng_purple_playlists_retry_required(tr::now);
	case PlaylistPlaybackPhase::Exhausted:
		return tr::lng_purple_playlists_exhausted(tr::now);
	case PlaylistPlaybackPhase::Retired:
		return tr::lng_purple_playlists_changed(tr::now);
	case PlaylistPlaybackPhase::Inactive:
		return QString();
	}
	return QString();
}

PlaylistView::PlaylistView(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		std::vector<PlaylistMessage> messages,
		QString playlistId,
		std::optional<uint64_t> focusedDocumentId)
: _box(box)
, _window(base::make_weak(controller.get()))
, _session(base::make_weak(&controller->session()))
, _account(SessionAccountKey(&controller->session()))
, _route(CaptureAccountSyncRouting(&controller->session()))
, _messages(std::move(messages))
, _playlistId(std::move(playlistId))
, _status(box->addRow(object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel)))
, _playbackLabel(box->addRow(object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel)))
, _rows(box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins()))
, _selectedSong(focusedDocumentId.value_or(0))
, _revealDocument(focusedDocumentId) {
}

bool PlaylistView::current() const {
	const auto session = _session.get();
	const auto controller = _window.get();
	return !_closed && session && controller && _route
		&& &controller->session() == session
		&& controller->window().sessionController() == controller
		&& session->account().maybeSession() == session
		&& !session->account().loggingOut()
		&& SessionAccountKey(session) == _account
		&& AccountSyncRoutingCurrent(session, *_route);
}

void PlaylistView::start() {
	updateTitle();
	_box->setWidth(st::boxWideWidth);
	const auto weak = base::make_weak(this);
	_box->setFocusCallback([=] {
		if (const auto self = weak.get()) self->focusView();
	});
	_box->boxClosing() | rpl::on_next([=] {
		if (const auto self = weak.get()) {
			self->_closed = true;
			++self->_generation;
			if (self->_songList) self->_songList->cancelInteraction();
		}
	}, _box->lifetime());
	_box->addButton(tr::lng_close(), [box = _box] { box->closeBox(); });
	if (!current()) {
		_status->setText(tr::lng_purple_playlists_changed(tr::now));
		return;
	}
	const auto guard = QPointer<Ui::GenericBox>(_box.get());
	_session.get()->lifetime().add([guard] {
		if (guard) guard->closeBox();
	});
	_window.get()->window().sessionControllerValue() | rpl::on_next([=] {
		const auto self = weak.get();
		if (self && !self->current()) {
			self->_box->closeBox();
		}
	}, _box->lifetime());
	SettingsChanges() | rpl::on_next([=] {
		const auto self = weak.get();
		if (self && !self->current()) self->_box->closeBox();
	}, _box->lifetime());
	AccountPlaylistPlaybackValue(_session.get()) | rpl::on_next([=](auto status) {
		const auto self = weak.get();
		if (self && self->current()) {
			self->playbackChanged(std::move(status));
		}
	}, _box->lifetime());
	Media::Player::instance()->updatedNotifier() | rpl::on_next([weak](const auto &) {
		if (const auto self = weak.get()) {
			if (self->current()) self->updateSongPlayback();
		}
	}, _box->lifetime());
	load(!_playlistId.isEmpty());
}

void PlaylistView::load(bool recordUse) {
	if (!current() || _busy) {
		return;
	}
	_busy = true;
	++_downloadGeneration;
	_verifiedDownloads.clear();
	if (_songList) {
		_songList->cancelInteraction();
		_songList->setVerifiedDownloads({});
	}
	_rows->setEnabled(false);
	_status->setText(tr::lng_purple_playlists_loading(tr::now));
	const auto generation = ++_generation;
	const auto weak = base::make_weak(this);
	auto done = [=](PlaylistAccountResult result) {
		const auto self = weak.get();
		if (self && self->current() && generation == self->_generation) {
			self->receive(std::move(result));
		}
	};
	if (recordUse) {
		RecordAccountPlaylistUse(_session.get(), { _playlistId, Now() }, std::move(done));
	} else {
		ReadAccountPlaylists(_session.get(), std::move(done));
	}
}

void PlaylistView::receive(PlaylistAccountResult result, bool consumingUndo) {
	++_downloadGeneration;
	_verifiedDownloads.clear();
	const auto ok = bool(result);
	const auto confirmedEdit = result.edit && *result.edit && result.edit->changed
		&& (ok || (result.write && result.write->libraryCommitted
			&& result.snapshot
			&& result.snapshot.library == result.edit->library));
	if (consumingUndo && (ok || confirmedEdit)) {
		_undo.reset();
	} else if (confirmedEdit) {
		_undo = std::move(result.edit->undo);
	}
	const auto snapshotStatus = result.snapshot.status;
	_busy = false;
	if (result.snapshot) {
		_snapshot = std::move(result.snapshot);
	} else {
		_snapshot.reset();
	}
	if (!ok) {
		_box->scrollToY(0);
		_status->setText(result.edit && !*result.edit
			? EditError(result.edit->error)
			: StoreError(result.write && !*result.write
				? result.write->status : snapshotStatus));
	} else {
		_status->setText(result.retentionStatus
			&& *result.retentionStatus != PlaylistDownloadStatus::Ready
			? tr::lng_purple_playlists_cleanup_pending(tr::now)
			: tr::lng_purple_playlists_local_only(tr::now));
	}
	render();
}

void PlaylistView::label(rpl::producer<QString> text) {
	_rows->add(object_ptr<Ui::FlatLabel>(_rows, std::move(text), st::boxLabel), st::boxRowPadding);
}

void PlaylistView::render() {
	if (_songList) {
		_selectedSong = _songList->selectedDocument();
		_songScrollTop = _songList->scrollTop();
		_songList->cancelInteraction();
	}
	if (_list && _list->current()) _cursorId = _list->current()->id;
	const auto filterFocused = _filterField && _filterField->hasFocus();
	_songList = nullptr;
	_list = nullptr;
	_actions = nullptr;
	_filterField = nullptr;
	_rows->clear();
	playbackChanged(_playback);
	_rows->setEnabled(true);
	updateTitle();
	if (!_snapshot) {
		return;
	}
	if (_playlistId.isEmpty()) {
		renderLibrary();
	} else {
		renderDetail();
	}
	const auto weak = base::make_weak(this);
	crl::on_main(_box, [=] {
		const auto self = weak.get();
		if (!self || !self->current()) return;
		if (filterFocused && self->_filterField) {
			self->_filterField->setFocusFast();
		} else {
			self->focusView();
		}
	});
}

void PlaylistView::updateTitle() {
	if (!_messages.empty()) {
		_box->setTitle(tr::lng_purple_playlists_add());
		return;
	}
	if (_deleted) {
		_box->setTitle(tr::lng_purple_playlists_deleted());
		return;
	}
	if (_snapshot && !_playlistId.isEmpty()) {
		const auto &library = *_snapshot->library;
		const auto i = library.playlists.find(_playlistId);
		if (i != end(library.playlists) && !i->second.isPartial()) {
			_box->setTitle(rpl::single(PlaylistTitle(_playlistId, i->second.title->value)));
			return;
		}
	}
	if (_snapshot && !_folder.isEmpty()) {
		const auto folders = ReadPlaylistFolders(*_snapshot->state);
		if (_folder == HyperFolderId()) {
			_box->setTitle(rpl::single(u"Hyper"_q));
			return;
		} else if (folders && folders->names.contains(_folder)) {
			_box->setTitle(rpl::single(folders->names.at(_folder)));
			return;
		}
	}
	_box->setTitle(tr::lng_purple_playlists_title());
}

void PlaylistView::focusView() {
	if (_list) {
		_list->setFocus();
	} else if (_actions) {
		_actions->setFocus();
	}
}

void PlaylistView::watchCursor(not_null<PlaylistKeyList*> list) {
	const auto weak = base::make_weak(this);
	list->cursorMoves() | rpl::on_next([=](QRect rect) {
		const auto self = weak.get();
		if (!self || !list->hasFocus()) return;
		const auto top = list->mapTo(self->_box->verticalLayout(), rect.topLeft()).y();
		self->_box->scrollToY(top, top + rect.height());
	}, list->lifetime());
}

void PlaylistView::addHints(std::vector<PlaylistKeyHint> hints) {
	const auto widget = _rows->add(object_ptr<PlaylistKeyHints>(_rows), style::margins());
	widget->setHints(std::move(hints));
}

std::vector<PlaylistKeyRow> PlaylistView::libraryRows() const {
	auto result = std::vector<PlaylistKeyRow>();
	if (!_snapshot) return result;
	using Icon = PlaylistKeyRow::Icon;
	const auto &library = *_snapshot->library;
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	const auto hyper = HyperFolderId();
	const auto picker = !_messages.empty();
	const auto liked = LikedPlaylistId();
	const auto tracks = [](size_t count) {
		return tr::lng_purple_playlists_tracks(tr::now, lt_count, count);
	};
	const auto contains = [&](const Playlist &playlist) {
		return picker && std::ranges::all_of(_messages, [&](const PlaylistMessage &message) {
			const auto song = playlist.songs->find(message.documentId);
			return song != end(*playlist.songs) && bool(song->second.value.source);
		});
	};
	if (_deleted) {
		for (const auto &[id, playlist] : library.playlists) {
			if (!playlist.isPartial() && playlist.deleted->value) {
				result.push_back({
					.id = id,
					.title = PlaylistTitle(id, playlist.title->value),
					.detail = tr::lng_purple_playlists_restore(tr::now),
				});
			}
		}
		return result;
	}
	const auto entries = ListVisiblePlaylists(library, _snapshot->state->recentUse);
	const auto placement = [&](const QString &id) {
		if (!folders) return QString();
		const auto i = folders->placements.find(id);
		return (i == folders->placements.end()) ? QString() : i->second;
	};
	if (_folder.isEmpty() || picker) {
		const auto i = std::ranges::find(entries, liked, &PlaylistListEntry::id);
		result.push_back({
			.id = liked,
			.title = tr::lng_purple_liked(tr::now),
			.detail = (i != entries.end())
				? tracks(i->visibleSongCount)
				: tr::lng_purple_playlists_tracks(tr::now, lt_count, 0),
			.icon = Icon::Liked,
			.checked = (i != entries.end()) && contains(library.playlists.at(liked)),
		});
	}
	for (const auto &entry : entries) {
		if (entry.id == liked || (!picker && placement(entry.id) != _folder)) continue;
		result.push_back({
			.id = entry.id,
			.title = entry.title,
			.detail = tracks(entry.visibleSongCount),
			.checked = contains(library.playlists.at(entry.id)),
		});
	}
	if (!picker && folders && _folder.isEmpty()) {
		auto ordered = std::vector<std::pair<QString, QString>>();
		for (const auto &[id, title] : folders->names) ordered.emplace_back(title, id);
		std::sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) {
			return a.first.localeAwareCompare(b.first) < 0;
		});
		const auto inside = [&](const QString &folder) {
			return std::ranges::count_if(entries, [&](const PlaylistListEntry &entry) {
				return entry.id != liked && placement(entry.id) == folder;
			});
		};
		for (const auto &[title, id] : ordered) {
			result.push_back({
				.id = u"folder:"_q + id,
				.title = title,
				.detail = tr::lng_purple_playlists_folder_count(tr::now, lt_count, inside(id)),
				.icon = Icon::Folder,
			});
		}
		result.push_back({
			.id = u"folder:"_q + hyper,
			.title = u"Hyper"_q,
			.detail = tr::lng_purple_playlists_folder_count(tr::now, lt_count, inside(hyper)),
			.icon = Icon::Hyper,
		});
	}
	if (!picker && _folder.isEmpty()) {
		result.push_back({
			.id = u"deleted"_q,
			.title = tr::lng_purple_playlists_deleted(tr::now),
			.icon = Icon::Deleted,
		});
	}
	if (picker || _folder != hyper) {
		const auto name = _filterText.trimmed();
		result.push_back({
			.id = u"new"_q,
			.title = name.isEmpty()
				? tr::lng_purple_playlists_new(tr::now)
				: tr::lng_purple_playlists_new_named(tr::now, lt_name, name),
			.key = u"a"_q,
			.icon = Icon::Add,
			.pinned = true,
		});
	}
	if (!picker && folders && _folder.isEmpty()) {
		result.push_back({
			.id = u"new-folder"_q,
			.title = tr::lng_purple_playlists_new_folder(tr::now),
			.key = u"o"_q,
			.icon = Icon::AddFolder,
			.pinned = true,
		});
	}
	return result;
}

std::vector<PlaylistKeyHint> PlaylistView::libraryHints() const {
	const auto picker = !_messages.empty();
	auto result = std::vector<PlaylistKeyHint>{
		{ { u"j"_q, u"k"_q }, tr::lng_purple_playlists_key_move(tr::now) },
		{ { u"gg"_q, u"G"_q }, tr::lng_purple_playlists_key_ends(tr::now) },
		{ { u"RET"_q }, picker
			? tr::lng_purple_playlists_key_add(tr::now)
			: _deleted
			? tr::lng_purple_playlists_restore(tr::now)
			: tr::lng_purple_playlists_key_open(tr::now) },
		{ { u"/"_q }, tr::lng_purple_playlists_key_filter(tr::now) },
	};
	if (!_deleted) {
		result.push_back({ { u"a"_q }, tr::lng_purple_playlists_new(tr::now) });
	}
	if (!picker && !_deleted) {
		if (_folder.isEmpty()) {
			result.push_back({ { u"o"_q }, tr::lng_purple_playlists_new_folder(tr::now) });
		}
		result.push_back({ { u"r"_q }, tr::lng_purple_playlists_key_rename(tr::now) });
		result.push_back({ { u"m"_q }, tr::lng_purple_playlist_move_to_folder(tr::now) });
	}
	if (!picker) {
		result.push_back({ { u"d"_q }, _deleted
			? tr::lng_purple_playlists_delete_forever(tr::now)
			: tr::lng_purple_playlists_key_delete(tr::now) });
	}
	if (_deleted || !_folder.isEmpty()) {
		result.push_back({ { u"h"_q }, tr::lng_purple_playlists_key_back(tr::now) });
	}
	if (_undo && _undo->hasUndo()) {
		result.push_back({ { u"u"_q }, tr::lng_purple_playlists_undo(tr::now) });
	}
	result.push_back({ { u"q"_q }, tr::lng_purple_playlists_key_close(tr::now) });
	return result;
}

void PlaylistView::renderLibrary() {
	const auto weak = base::make_weak(this);
	const auto field = _rows->add(object_ptr<Ui::InputField>(
		_rows,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_purple_playlists_filter()), st::boxRowPadding);
	_filterField = field;
	field->setText(_filterText);
	const auto list = _rows->add(object_ptr<PlaylistKeyList>(_rows), style::margins());
	_list = list;
	list->setEmptyState(_deleted
		? tr::lng_purple_playlists_deleted_empty(tr::now)
		: tr::lng_purple_playlists_empty_title(tr::now),
		_deleted ? QString() : tr::lng_purple_playlists_empty_hint(tr::now));
	list->setFilter(_filterText);
	list->setRows(libraryRows(), _cursorId);
	list->setActivated([=](PlaylistKeyRow row) {
		if (const auto self = weak.get()) self->activate(row);
	});
	list->setKeyHandler([=](not_null<QKeyEvent*> e) {
		const auto self = weak.get();
		return self && self->libraryKey(e);
	});
	watchCursor(list);
	field->changes() | rpl::on_next([=] {
		const auto self = weak.get();
		if (!self || self->_list != list) return;
		self->_filterText = field->getLastText();
		list->setFilter(self->_filterText);
		list->setRows(self->libraryRows());
	}, field->lifetime());
	field->submits() | rpl::on_next([=] {
		list->setFocus();
		list->activateCurrent();
	}, field->lifetime());
	base::install_event_filter(field->rawTextEdit(), [=](not_null<QEvent*> event) {
		if (event->type() != QEvent::KeyPress) return base::EventFilterResult::Continue;
		const auto key = static_cast<QKeyEvent*>(event.get())->key();
		if (key == Qt::Key_Escape) {
			if (field->getLastText().isEmpty()) {
				list->setFocus();
			} else {
				field->setText(QString());
			}
			return base::EventFilterResult::Cancel;
		} else if (key == Qt::Key_Down || key == Qt::Key_Up) {
			list->setFocus();
			list->move(key == Qt::Key_Down ? 1 : -1);
			return base::EventFilterResult::Cancel;
		}
		return base::EventFilterResult::Continue;
	});
	const auto userPlaylists = std::ranges::count_if(libraryRows(), [](const PlaylistKeyRow &row) {
		return row.icon == PlaylistKeyRow::Icon::Playlist;
	});
	if (!_deleted && _messages.empty() && _folder.isEmpty() && !userPlaylists) {
		_rows->add(object_ptr<Ui::FlatLabel>(
			_rows,
			tr::lng_purple_playlists_empty_hint(),
			st::boxDividerLabel), st::boxRowPadding);
	}
	addHints(libraryHints());
}

void PlaylistView::activate(const PlaylistKeyRow &row) {
	if (!current() || _busy || !_snapshot) return;
	const auto &library = *_snapshot->library;
	if (row.id == u"new"_q) {
		const auto title = _filterText.trimmed();
		if (title.isEmpty()) {
			name(false);
		} else {
			createNamed(title);
		}
	} else if (row.id == u"new-folder"_q) {
		nameFolder({});
	} else if (row.id == u"deleted"_q) {
		showLibrary(true);
	} else if (row.id.startsWith(u"folder:"_q)) {
		_filterText.clear();
		showFolder(row.id.mid(7));
	} else if (_deleted) {
		edit({ .kind = PlaylistAccountEditKind::Restore, .playlistId = row.id });
	} else if (row.id == LikedPlaylistId() && !library.playlists.contains(row.id)) {
		createLiked();
	} else if (!_messages.empty()) {
		add(row.id);
	} else {
		_filterText.clear();
		showDetail(row.id);
	}
}

bool PlaylistView::libraryKey(not_null<QKeyEvent*> e) {
	const auto mods = e->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
	if (mods) return false;
	const auto row = _list ? _list->current() : nullptr;
	const auto picker = !_messages.empty();
	const auto liked = row && row->id == LikedPlaylistId();
	const auto playlist = row && !row->id.contains(':') && !liked
		&& row->id != u"new"_q && row->id != u"new-folder"_q && row->id != u"deleted"_q;
	const auto folder = row && row->id.startsWith(u"folder:"_q)
		&& row->id.mid(7) != HyperFolderId();
	switch (e->key()) {
	case Qt::Key_Slash:
	case Qt::Key_I:
		if (_filterField) _filterField->setFocusFast();
		return true;
	case Qt::Key_A:
	case Qt::Key_N:
		if (!_deleted && _folder != HyperFolderId()) name(false);
		return true;
	case Qt::Key_O:
		if (!picker && !_deleted && _folder.isEmpty()) nameFolder({});
		return true;
	case Qt::Key_R:
		if (e->modifiers() & Qt::ShiftModifier) {
			load();
		} else if (!picker && !_deleted && playlist) {
			name(true, row->id);
		} else if (!picker && folder) {
			nameFolder(row->id.mid(7));
		}
		return true;
	case Qt::Key_M:
		if (!picker && !_deleted && playlist) movePlaylist(row->id);
		return true;
	case Qt::Key_D:
	case Qt::Key_Delete:
		if (picker) return true;
		if (playlist) {
			confirmDelete(row->id, _deleted);
		} else if (folder) {
			const auto id = row->id.mid(7);
			const auto weak = base::make_weak(this);
			_window.get()->show(Ui::MakeConfirmBox({
				.text = tr::lng_purple_playlist_remove_folder_confirm(tr::now),
				.confirmed = [=](Fn<void()> close) {
					close();
					if (const auto live = weak.get()) {
						live->edit({
							.kind = PlaylistAccountEditKind::RemoveFolder,
							.folderId = id,
						});
					}
				},
				.confirmText = tr::lng_purple_playlist_remove_folder(),
				.confirmStyle = &st::attentionBoxButton,
			}));
		}
		return true;
	case Qt::Key_U:
		if (_undo && _undo->hasUndo()) {
			edit({ .kind = PlaylistAccountEditKind::Undo, .undo = *_undo });
		}
		return true;
	case Qt::Key_H:
	case Qt::Key_Backspace:
	case Qt::Key_Left:
		return back();
	case Qt::Key_Q:
		_box->closeBox();
		return true;
	}
	return false;
}

bool PlaylistView::back() {
	if (!_playlistId.isEmpty()) {
		showLibrary(false);
		return true;
	} else if (_deleted) {
		showLibrary(false);
		return true;
	} else if (!_folder.isEmpty()) {
		const auto folder = _folder;
		_cursorId = u"folder:"_q + folder;
		showFolder({});
		return true;
	}
	return false;
}

void PlaylistView::confirmDelete(const QString &id, bool forever) {
	if (!current() || _busy || !_snapshot || id == LikedPlaylistId()) return;
	const auto &library = *_snapshot->library;
	const auto i = library.playlists.find(id);
	if (i == end(library.playlists) || i->second.isPartial()) return;
	const auto title = i->second.title->value;
	const auto weak = base::make_weak(this);
	_window.get()->show(Ui::MakeConfirmBox({
		.text = forever
			? tr::lng_purple_playlists_delete_forever_confirm(tr::now, lt_name, title)
			: tr::lng_purple_playlists_delete_confirm(tr::now, lt_name, title),
		.confirmed = [=](Fn<void()> close) {
			close();
			if (const auto live = weak.get()) {
				live->edit({
					.kind = forever
						? PlaylistAccountEditKind::DeleteForever
						: PlaylistAccountEditKind::Delete,
					.playlistId = id,
				});
			}
		},
		.confirmText = forever
			? tr::lng_purple_playlists_delete_forever()
			: tr::lng_purple_playlists_key_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void PlaylistView::createNamed(const QString &title) {
	const auto valid = CreatePlaylist(
		{},
		title,
		QByteArray(kPlaylistIdEntropyBytes, char(0)),
		Now(),
		_account.userId);
	if (!valid) {
		_status->setText(tr::lng_purple_playlists_bad_name(tr::now));
		return;
	}
	_filterText.clear();
	edit({
		.kind = PlaylistAccountEditKind::Create,
		.title = title,
		.folderId = (_messages.empty() && _folder != HyperFolderId()) ? _folder : QString(),
		.entropy = Entropy(),
	});
}

void PlaylistView::createLiked() {
	edit({
		.kind = PlaylistAccountEditKind::Create,
		.title = QString::fromLatin1(kLikedPlaylistTitle),
		.entropy = LikedPlaylistEntropy(),
	});
}

std::vector<PlaylistKeyRow> PlaylistView::detailActions() const {
	auto result = std::vector<PlaylistKeyRow>();
	if (!_snapshot) return result;
	const auto &library = *_snapshot->library;
	const auto i = library.playlists.find(_playlistId);
	if (i == end(library.playlists) || i->second.isPartial() || i->second.deleted->value) {
		return result;
	}
	using Icon = PlaylistKeyRow::Icon;
	const auto builtIn = (_playlistId == LikedPlaylistId());
	const auto songs = !PlaylistVisibleSongIds(i->second).empty();
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	const auto action = [&](QString id, QString title, QString key, const style::icon *glyph) {
		result.push_back({
			.id = std::move(id),
			.title = std::move(title),
			.key = std::move(key),
			.icon = Icon::Action,
			.glyph = glyph,
		});
	};
	if (songs) {
		action(u"play"_q, tr::lng_purple_playlists_play(tr::now), u"p"_q, &st::menuIconSoundOn);
		action(u"shuffle"_q, tr::lng_audio_player_shuffle(tr::now), u"s"_q, &st::menuIconChangeOrder);
	}
	if (_playback.playlistId == _playlistId
		&& _playback.phase == PlaylistPlaybackPhase::RetryRequired) {
		action(u"retry"_q, tr::lng_purple_playlists_retry(tr::now), u"t"_q, &st::menuIconRestore);
	}
	action(u"downloads"_q, tr::lng_purple_playlist_downloads(tr::now), u"w"_q, &st::menuIconDownload);
	if (!builtIn) {
		action(u"rename"_q, tr::lng_purple_playlists_rename(tr::now), u"r"_q, &st::menuIconEdit);
		if (folders) {
			action(u"move"_q, tr::lng_purple_playlist_move_to_folder(tr::now), u"m"_q, &st::menuIconAddToFolder);
		}
	}
	action(u"copy"_q, tr::lng_purple_playlists_copy(tr::now), u"c"_q, &st::menuIconCopy);
	if (songs) {
		action(u"remove"_q, tr::lng_purple_playlists_remove(tr::now), u"x"_q, &st::menuIconRemove);
		action(u"check"_q, tr::lng_purple_playlist_check_download(tr::now), u"v"_q, &st::menuIconInfo);
	}
	if (_undo && _undo->hasUndo()) {
		action(u"undo"_q, tr::lng_purple_playlists_undo(tr::now), u"u"_q, &st::menuIconRestore);
	}
	if (!builtIn) {
		action(u"delete"_q, tr::lng_purple_playlists_delete(tr::now), u"d"_q, &st::menuIconDelete);
		result.back().danger = true;
	}
	return result;
}

void PlaylistView::runAction(const QString &id) {
	if (!current() || _busy || !_snapshot) return;
	const auto &library = *_snapshot->library;
	const auto i = library.playlists.find(_playlistId);
	if (i == end(library.playlists)) return;
	if (id == u"play"_q) {
		play();
	} else if (id == u"shuffle"_q) {
		Core::App().settings().setPlayerOrderMode(Media::OrderMode::Shuffle);
		play();
	} else if (id == u"retry"_q) {
		if (_playback.playlistId == _playlistId
			&& _playback.phase == PlaylistPlaybackPhase::RetryRequired) {
			RetryAccountPlaylistPlayback(_session.get());
		}
	} else if (id == u"downloads"_q) {
		const auto weak = base::make_weak(this);
		ShowPlaylistDownloadsBox(_window.get(), _playlistId, [weak] {
			if (const auto self = weak.get()) self->load();
		});
	} else if (id == u"rename"_q) {
		name(true);
	} else if (id == u"move"_q) {
		movePlaylist();
	} else if (id == u"copy"_q) {
		edit({ .kind = PlaylistAccountEditKind::Copy, .entropy = Entropy(), .source = i->second });
	} else if (id == u"remove"_q) {
		const auto song = _songList ? _songList->selectedDocument() : 0;
		if (song) edit({
			.kind = PlaylistAccountEditKind::RemoveSongs,
			.playlistId = _playlistId,
			.documentIds = { song },
		});
	} else if (id == u"check"_q) {
		verifySelectedDownload();
	} else if (id == u"undo"_q) {
		if (_undo && _undo->hasUndo()) {
			edit({ .kind = PlaylistAccountEditKind::Undo, .undo = *_undo });
		}
	} else if (id == u"delete"_q) {
		confirmDelete(_playlistId, false);
	}
}

bool PlaylistView::detailKey(not_null<QKeyEvent*> e) {
	const auto mods = e->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
	if (mods) return false;
	const auto key = e->key();
	if (key == Qt::Key_H || key == Qt::Key_Backspace) {
		return back();
	} else if (key == Qt::Key_Q) {
		_box->closeBox();
		return true;
	}
	const auto text = e->text().toLower();
	if (text.isEmpty()) return false;
	for (const auto &row : detailActions()) {
		if (row.key == text) {
			runAction(row.id);
			return true;
		}
	}
	return false;
}

void PlaylistView::renderDetail() {
	const auto weak = base::make_weak(this);
	const auto &library = *_snapshot->library;
	const auto i = library.playlists.find(_playlistId);
	if (i == end(library.playlists) || i->second.isPartial() || i->second.deleted->value) {
		label(tr::lng_purple_playlists_not_found());
		addHints({ { { u"h"_q }, tr::lng_purple_playlists_key_back(tr::now) } });
		return;
	}
	const auto &playlist = i->second;
	const auto songs = PlaylistVisibleSongIds(playlist);
	label(rpl::single(tr::lng_purple_playlists_tracks(tr::now, lt_count, songs.size())));
	const auto actions = _rows->add(object_ptr<PlaylistKeyList>(_rows), style::margins());
	_actions = actions;
	actions->setRows(detailActions(), _cursorId);
	actions->setActivated([=](PlaylistKeyRow row) {
		if (const auto self = weak.get()) self->runAction(row.id);
	});
	actions->setKeyHandler([=](not_null<QKeyEvent*> e) {
		const auto self = weak.get();
		return self && self->detailKey(e);
	});
	watchCursor(actions);
	if (songs.empty()) {
		label(tr::lng_purple_playlists_empty_songs());
	} else {
		auto rows = std::vector<PlaylistSongListRow>();
		rows.reserve(songs.size());
		for (const auto id : songs) {
			const auto &meta = playlist.songs->at(id).value.source->meta;
			rows.push_back({
				.documentId = id,
				.title = meta.title.isEmpty() ? tr::lng_purple_playlists_untitled(tr::now) : meta.title,
				.performer = meta.performer,
				.duration = Ui::FormatDurationText(meta.duration),
			});
		}
		_songList = _rows->add(object_ptr<PlaylistSongList>(
			_rows,
			std::move(rows),
			_selectedSong,
			_songScrollTop,
			[weak](uint64_t id) {
				if (const auto self = weak.get()) self->play(id);
			},
			[weak](std::vector<uint64_t> order) {
				if (const auto self = weak.get()) self->reorder(std::move(order));
			}), style::margins());
		const auto songList = _songList.data();
		const auto pendingG = std::make_shared<bool>(false);
		_songList->setKeyHandler([=](QKeyEvent *e) {
			const auto self = weak.get();
			if (!self) return false;
			const auto plain = !(e->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier));
			const auto shift = (e->modifiers() & Qt::ShiftModifier) != 0;
			const auto g = std::exchange(*pendingG, false);
			if (!plain) return self->detailKey(e);
			switch (e->key()) {
			case Qt::Key_J: songList->navigate(TrackListAction::Down); return true;
			case Qt::Key_K: songList->navigate(TrackListAction::Up); return true;
			case Qt::Key_G:
				if (shift) {
					songList->navigate(TrackListAction::Last);
				} else if (g) {
					songList->navigate(TrackListAction::First);
				} else {
					*pendingG = true;
				}
				return true;
			}
			return self->detailKey(e);
		});
		_songList->setVerifiedDownloads(_verifiedDownloads);
		updateSongPlayback();
		if (_revealDocument && std::find(songs.begin(), songs.end(), *_revealDocument) != songs.end()) {
			const auto list = _songList.data();
			_revealDocument.reset();
			crl::on_main(list, [=] {
				const auto self = weak.get();
				if (!self || !self->current() || self->_songList != list) return;
				self->_box->scrollToWidget(list);
				list->focusSelected();
			});
		}
		_revealDocument.reset();
	}
	auto hints = std::vector<PlaylistKeyHint>{
		{ { u"j"_q, u"k"_q }, tr::lng_purple_playlists_key_move(tr::now) },
	};
	if (!songs.empty()) {
		hints.push_back({ { u"RET"_q }, tr::lng_purple_playlists_play(tr::now) });
		hints.push_back({ { u"TAB"_q }, tr::lng_purple_playlists_key_songs(tr::now) });
		hints.push_back({ { u"M-↑"_q, u"M-↓"_q }, tr::lng_purple_playlists_key_reorder(tr::now) });
	}
	hints.push_back({ { u"h"_q }, tr::lng_purple_playlists_key_back(tr::now) });
	hints.push_back({ { u"q"_q }, tr::lng_purple_playlists_key_close(tr::now) });
	addHints(std::move(hints));
}

void PlaylistView::verifySelectedDownload() {
	if (!current() || _busy || !_songList || !_snapshot) return;
	const auto id = _songList->selectedDocument();
	if (!id) return;
	const auto weak = base::make_weak(this);
	const auto playlist = _playlistId;
	const auto generation = _generation;
	const auto verification = ++_downloadGeneration;
	_verifiedDownloads.erase(id);
	_songList->setVerifiedDownloads(_verifiedDownloads);
	if (!weak) return;
	RequestAccountPlaylistDownloads(_session.get(), {
		.kind = PlaylistDownloadRequestKind::Verify,
		.playlistId = playlist,
		.documentId = id,
	}, [weak, id, playlist, generation, verification](PlaylistAccountResult result) {
		const auto self = weak.get();
		if (!self || !self->current() || self->_playlistId != playlist
			|| self->_generation != generation || self->_downloadGeneration != verification
			|| !self->_songList) return;
		if (result && result.downloads && result.downloads->verified.contains(id)) {
			self->_verifiedDownloads.insert(id);
		}
		self->_songList->setVerifiedDownloads(self->_verifiedDownloads);
		if (!weak) return;
		self->_status->setText(!result
			? tr::lng_purple_playlist_download_failed(tr::now)
			: self->_verifiedDownloads.contains(id)
			? tr::lng_purple_playlist_download_verified(tr::now)
			: tr::lng_purple_playlist_download_absent(tr::now));
	});
}

void PlaylistView::showLibrary(bool deleted) {
	if (!current() || _busy) return;
	if (_songList) _songList->cancelInteraction();
	_songList = nullptr;
	_selectedSong = 0;
	_currentSong = 0;
	_songScrollTop = 0;
	_revealDocument.reset();
	_playlistId.clear();
	_deleted = deleted;
	_playbackLabel->setText(QString());
	load();
}

void PlaylistView::showFolder(QString folder) {
	if (!current() || _busy) return;
	_folder = std::move(folder);
	showLibrary(false);
}

void PlaylistView::nameFolder(QString folder) {
	if (!current() || _busy || !_snapshot) return;
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	if (!folders || (!folder.isEmpty() && !folders->names.contains(folder))) return;
	const auto weak = base::make_weak(this);
	const auto title = folder.isEmpty() ? QString() : folders->names.at(folder);
	const auto id = folder.isEmpty() ? FormatPlaylistId(Entropy()).value_or(QString()) : folder;
	if (id.isEmpty()) return;
	_window.get()->show(Box<Ui::GenericBox>([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(folder.isEmpty()
			? tr::lng_purple_playlists_new_folder()
			: tr::lng_purple_playlists_rename_folder());
		const auto field = box->addRow(object_ptr<Ui::InputField>(box,
			st::defaultInputField, Ui::InputField::Mode::SingleLine, tr::lng_purple_playlists_folder_name()));
		field->setText(title);
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto submit = [=] {
			const auto self = weak.get();
			if (!self || !self->current() || self->_busy || !self->_snapshot) return;
			const auto name = field->getLastText().trimmed();
			auto currentFolders = ReadPlaylistFolders(*self->_snapshot->state);
			if (!currentFolders || !SetPlaylistFolderName(*currentFolders, id, name)) {
				field->showError();
				return;
			}
			box->closeBox();
			if (const auto live = weak.get(); live && live->current()) {
				live->edit({ .kind = PlaylistAccountEditKind::SetFolderName,
					.title = name, .folderId = id });
			}
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(tr::lng_settings_save(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void PlaylistView::movePlaylist(QString playlistId) {
	if (playlistId.isEmpty()) playlistId = _playlistId;
	if (!current() || _busy || !_snapshot || playlistId.isEmpty()
		|| playlistId == LikedPlaylistId()) return;
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	if (!folders) return;
	auto ids = std::vector<QString>{ QString() };
	auto labels = std::vector<QString>{ tr::lng_purple_playlist_top_level(tr::now) };
	const auto current = folders->placements.find(playlistId);
	auto index = 0;
	for (const auto &[id, name] : folders->names) {
		if (current != folders->placements.end() && current->second == id) {
			index = int(ids.size());
		}
		ids.push_back(id);
		labels.push_back(name);
	}
	if (current != folders->placements.end() && current->second == HyperFolderId()) {
		index = -1;
	}
	const auto weak = base::make_weak(this);
	_window.get()->show(Box<Ui::GenericBox>([=](not_null<Ui::GenericBox*> box) {
		SingleChoiceBox(box, {
			.title = tr::lng_purple_playlist_move_to_folder(),
			.options = labels,
			.initialSelection = index,
			.callback = [=](int chosen) {
				if (const auto self = weak.get(); self
					&& chosen >= 0 && chosen < int(ids.size())) {
					self->edit({ .kind = PlaylistAccountEditKind::MoveToFolder,
						.playlistId = playlistId, .folderId = ids[chosen] });
				}
			},
		});
	}));
}

void PlaylistView::showDetail(const QString &id) {
	if (!current() || _busy) return;
	if (_songList) _songList->cancelInteraction();
	_songList = nullptr;
	_selectedSong = 0;
	_currentSong = 0;
	_songScrollTop = 0;
	_revealDocument.reset();
	_playlistId = id;
	playbackChanged(_playback);
	load(true);
}

void PlaylistView::name(bool rename, QString id) {
	if (!current() || _busy || !_snapshot) return;
	const auto weak = base::make_weak(this);
	if (id.isEmpty()) id = _playlistId;
	if (rename && (id.isEmpty() || id == LikedPlaylistId())) return;
	const auto title = rename ? _snapshot->library->playlists.at(id).title->value : QString();
	_window.get()->show(Box<Ui::GenericBox>([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rename ? tr::lng_purple_playlists_rename() : tr::lng_purple_playlists_new());
		const auto field = box->addRow(object_ptr<Ui::InputField>(box,
			st::defaultInputField, Ui::InputField::Mode::SingleLine, tr::lng_purple_playlists_name()));
		field->setText(title);
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto submit = [=] {
			const auto self = weak.get();
			if (!self || !self->current() || self->_busy) {
				box->closeBox();
				return;
			}
			const auto name = field->getLastText().trimmed();
			const auto valid = CreatePlaylist(
				{},
				name,
				QByteArray(kPlaylistIdEntropyBytes, char(0)),
				Now(),
				self->_account.userId);
			if (!valid) {
				field->showError();
				return;
			}
			self->edit({ .kind = rename ? PlaylistAccountEditKind::Rename : PlaylistAccountEditKind::Create,
				.playlistId = id, .title = name,
				.folderId = !rename && self->_folder != HyperFolderId() ? self->_folder : QString(),
				.entropy = rename ? QByteArray() : Entropy() });
			box->closeBox();
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(tr::lng_settings_save(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void PlaylistView::edit(PlaylistAccountEdit request) {
	if (!current() || _busy) return;
	request.nowMs = Now();
	_busy = true;
	if (_songList) _songList->cancelInteraction();
	_rows->setEnabled(false);
	const auto kind = request.kind;
	const auto generation = ++_generation;
	_status->setText(tr::lng_purple_playlists_saving(tr::now));
	const auto weak = base::make_weak(this);
	EditAccountPlaylists(_session.get(), std::move(request), [=](auto result) {
		const auto self = weak.get();
		if (!self || !self->current() || generation != self->_generation) return;
		const auto ok = bool(result);
		const auto id = result.edit ? result.edit->playlistId : QString();
		const auto added = result.edit ? result.edit->addedCount : size_t(0);
		const auto relinked = result.edit ? result.edit->relinkedCount : size_t(0);
		if (ok && (kind == PlaylistAccountEditKind::Delete || kind == PlaylistAccountEditKind::Restore)) {
			self->_playlistId.clear();
		}
		if (ok && kind == PlaylistAccountEditKind::Create && self->_messages.empty()) self->_playlistId = id;
		self->receive(std::move(result), kind == PlaylistAccountEditKind::Undo);
		const auto afterRender = weak.get();
		if (!afterRender || !afterRender->current()
			|| generation != afterRender->_generation) return;
		if (ok && kind == PlaylistAccountEditKind::Create && !afterRender->_messages.empty()) afterRender->add(id);
		if (ok && kind == PlaylistAccountEditKind::AddSongs) {
			const auto msg = added
				? tr::lng_purple_playlists_added(tr::now)
				: relinked ? tr::lng_purple_playlists_relinked(tr::now)
				: tr::lng_purple_playlists_already(tr::now);
			const auto boxShow = afterRender->_box->uiShow();
			ShowPurpleAck({
				.scope = u"Playlists"_q,
				.text = msg,
				.severity = ModalNotices::NoticeSeverity::Info,
				.fallbackToast = [=] { if (boxShow && boxShow->valid()) { boxShow->showToast(msg); } },
			});
			if (!afterRender->_messages.empty()) afterRender->_box->closeBox();
		}
	});
}

void PlaylistView::reorder(std::vector<uint64_t> documentIds) {
	if (!current() || _busy || !_snapshot || _playlistId.isEmpty()) return;
	const auto i = _snapshot->library->playlists.find(_playlistId);
	if (i == _snapshot->library->playlists.end() || i->second.isPartial() || i->second.deleted->value) return;
	const auto saved = PlaylistVisibleSongIds(i->second);
	if (documentIds == saved) return;
	auto sorted = documentIds;
	auto expected = saved;
	std::sort(sorted.begin(), sorted.end());
	std::sort(expected.begin(), expected.end());
	if (sorted != expected) return;
	if (_songList) _revealDocument = _songList->selectedDocument();
	edit({
		.kind = PlaylistAccountEditKind::ReorderSongs,
		.playlistId = _playlistId,
		.documentIds = std::move(documentIds),
	});
}

void PlaylistView::add(const QString &id) {
	if (!current() || _busy || _messages.empty()) return;
	auto songs = std::vector<PlaylistAddSongInput>();
	songs.reserve(_messages.size());
	for (const auto &message : _messages) {
		const auto input = CapturePlaylistSong(_session.get(), message);
		if (!input) {
			_status->setText(tr::lng_purple_playlists_song_missing(tr::now));
			return;
		}
		songs.push_back(*input);
	}
	edit({ .kind = PlaylistAccountEditKind::AddSongs, .playlistId = id, .songs = std::move(songs) });
}

void PlaylistView::play(std::optional<uint64_t> documentId) {
	if (!current() || _busy || _playlistId.isEmpty()) return;
	const auto weak = base::make_weak(this);
	const auto id = _playlistId;
	PlayAccountPlaylist(_session.get(), id, documentId);
	if (const auto self = weak.get()) {
		if (self->current() && self->_playlistId == id) self->load(true);
	}
}

void PlaylistView::playbackChanged(PlaylistPlaybackStatus status) {
	_playback = std::move(status);
	if (_actions) {
		_actions->setRows(detailActions());
	}
	_playbackLabel->setText(_playback.playlistId == _playlistId
		? PlaybackText(_playback) : QString());
	updateSongPlayback();
}

void PlaylistView::updateSongPlayback() {
	if (!_songList) return;
	const auto belongs = _playback.playlistId == _playlistId
		&& _playback.phase != PlaylistPlaybackPhase::Inactive
		&& _playback.phase != PlaylistPlaybackPhase::Retired;
	const auto session = _session.get();
	const auto target = session
		? CurrentAccountPlaylistTarget(
			session,
			Media::Player::instance()->current(AudioMsgId::Type::Song))
		: std::nullopt;
	_currentSong = target && target->playlistId == _playlistId
		? target->documentId : 0;
	auto state = QString();
	if (belongs && _playback.problem != PlaylistPlaybackProblem::None) {
		state = PlaybackText(_playback);
	} else if (belongs && _playback.sourceStatus) {
		switch (*_playback.sourceStatus) {
		case PlaylistSongStatus::Ready: state = tr::lng_purple_playlists_source_ready(tr::now); break;
		case PlaylistSongStatus::EarlierCopy: state = tr::lng_purple_playlists_earlier_copy(tr::now); break;
		case PlaylistSongStatus::Deleted: state = tr::lng_purple_playlists_source_deleted(tr::now); break;
		case PlaylistSongStatus::NoAccess: state = tr::lng_purple_playlists_source_no_access(tr::now); break;
		case PlaylistSongStatus::Changed: state = tr::lng_purple_playlists_source_changed(tr::now); break;
		case PlaylistSongStatus::Restricted: state = tr::lng_purple_playlists_source_restricted(tr::now); break;
		case PlaylistSongStatus::InvalidInput: state = tr::lng_purple_playlists_source_failed(tr::now); break;
		case PlaylistSongStatus::Resolving: state = tr::lng_purple_playlists_resolving(tr::now); break;
		case PlaylistSongStatus::Failed: state = tr::lng_purple_playlists_retry_required(tr::now); break;
		}
	} else if (belongs && _playback.phase == PlaylistPlaybackPhase::Resolving) {
		state = tr::lng_purple_playlists_resolving(tr::now);
	}
	const auto unavailable = belongs && _playback.sourceStatus
		&& (*_playback.sourceStatus == PlaylistSongStatus::Deleted
			|| *_playback.sourceStatus == PlaylistSongStatus::NoAccess
			|| *_playback.sourceStatus == PlaylistSongStatus::Changed
			|| *_playback.sourceStatus == PlaylistSongStatus::Restricted
			|| *_playback.sourceStatus == PlaylistSongStatus::InvalidInput);
	_songList->setPlayback(
		_currentSong,
		belongs ? _playback.documentId : 0,
		std::move(state),
		unavailable);
}

void Open(
		not_null<Window::SessionController*> controller,
		std::vector<PlaylistMessage> messages,
		QString playlistId = {},
		std::optional<uint64_t> focusedDocumentId = std::nullopt) {
	controller->show(Box<Ui::GenericBox>([=](not_null<Ui::GenericBox*> box) {
		const auto view = box->lifetime().make_state<PlaylistView>(box, controller, messages, playlistId, focusedDocumentId);
		view->start();
	}));
}

} // namespace

void AddPlaylistsMenuRow(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller) {
	const auto row = menu->add(object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
		menu, ::Settings::CreateButtonWithIcon(menu, tr::lng_purple_playlists_title(),
			st::mainMenuButton, { &st::menuIconFile })));
	row->toggleOn(rpl::single(rpl::empty) | rpl::then(SettingsChanges()) | rpl::map([] {
		return ActiveSettings().playlists.menuItem;
	}) | rpl::distinct_until_changed());
	row->finishAnimating();
	const auto weak = base::make_weak(controller.get());
	const auto session = base::make_weak(&controller->session());
	row->entity()->setClickedCallback([weak, session] {
		const auto controller = weak.get();
		if (controller && session && &controller->session() == session.get()
			&& controller->window().sessionController() == controller) {
			ShowPlaylistsBox(controller);
		}
	});
	AddMusicMenuRow(menu, controller);
}

void ShowPlaylistsBox(not_null<Window::SessionController*> controller) {
	Open(controller, {});
}

void ShowPlaylistBox(
		not_null<Window::SessionController*> controller,
		const QString &playlistId,
		std::optional<uint64_t> focusedDocumentId) {
	Open(controller, {}, playlistId, focusedDocumentId);
}

void ShowPlaylistPicker(
		not_null<Window::SessionController*> controller,
		PlaylistMessage message) {
	ShowPlaylistPicker(controller, std::vector{ message });
}

void ShowPlaylistPicker(
		not_null<Window::SessionController*> controller,
		std::vector<PlaylistMessage> messages) {
	if (!messages.empty() && std::ranges::all_of(messages, [=](const PlaylistMessage &message) {
		return bool(CapturePlaylistSong(&controller->session(), message));
	})) {
		Open(controller, std::move(messages));
	}
}

void ToggleLikedTracks(
		not_null<Window::SessionController*> controller,
		std::vector<PlaylistMessage> messages) {
	const auto session = &controller->session();
	const auto ack = [=](QString text, bool problem) {
		ShowPurpleAck({
			.session = session,
			.scope = tr::lng_purple_liked(tr::now),
			.text = std::move(text),
			.severity = problem
				? ModalNotices::NoticeSeverity::Warning
				: ModalNotices::NoticeSeverity::Info,
		});
	};
	if (messages.empty()) {
		ack(tr::lng_purple_liked_nothing(tr::now), true);
		return;
	}
	auto songs = std::vector<PlaylistAddSongInput>();
	songs.reserve(messages.size());
	for (const auto &message : messages) {
		const auto input = CapturePlaylistSong(session, message);
		if (!input) {
			ack(tr::lng_purple_music_track_unavailable(tr::now), true);
			return;
		}
		songs.push_back(*input);
	}
	EditAccountPlaylists(session, {
		.kind = PlaylistAccountEditKind::ToggleLiked,
		.songs = std::move(songs),
		.nowMs = Now(),
	}, [=](PlaylistAccountResult result) {
		if (!result) {
			ack(result.edit && !*result.edit
				? EditError(result.edit->error)
				: StoreError(result.write && !*result.write
					? result.write->status : result.snapshot.status), true);
		} else if (const auto removed = result.edit->removedCount) {
			ack(tr::lng_purple_liked_removed(tr::now, lt_count, removed), false);
		} else if (const auto added = result.edit->addedCount + result.edit->relinkedCount) {
			ack(tr::lng_purple_liked_added(tr::now, lt_count, added), false);
		} else {
			ack(tr::lng_purple_liked_already(tr::now), false);
		}
	});
}

std::optional<PlaylistMessage> NowPlayingSong(
		not_null<Window::SessionController*> controller) {
	const auto current = Media::Player::instance()->current(AudioMsgId::Type::Song);
	const auto document = current.audio();
	if (!document || &document->session() != &controller->session()
		|| !current.contextId()) {
		return std::nullopt;
	}
	return PlaylistMessage{ current.contextId(), document->id };
}

void ToggleLikedNowPlaying(not_null<Window::SessionController*> controller) {
	const auto song = NowPlayingSong(controller);
	ToggleLikedTracks(controller, song
		? std::vector{ *song }
		: std::vector<PlaylistMessage>());
}

std::set<uint64_t> LikedSongs(const PlaylistStoreRead &snapshot) {
	if (!snapshot) return {};
	const auto i = snapshot.library->playlists.find(LikedPlaylistId());
	if (i == end(snapshot.library->playlists) || i->second.isPartial()
		|| i->second.deleted->value) {
		return {};
	}
	const auto ids = PlaylistVisibleSongIds(i->second);
	return { ids.begin(), ids.end() };
}

} // namespace Purple
