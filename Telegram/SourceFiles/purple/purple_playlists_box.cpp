#include "purple/purple_playlists_box.h"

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

#include <algorithm>
#include <set>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Purple {
namespace {

constexpr auto kPageSize = size_t(25);

class PlaylistActionButton final : public Ui::SettingsButton {
public:
	PlaylistActionButton(
			not_null<QWidget*> parent,
			not_null<Ui::GenericBox*> box,
			rpl::producer<QString> text)
	: SettingsButton(parent, std::move(text), st::settingsButtonNoIcon)
	, _box(box) {
		setFocusPolicy(Qt::TabFocus);
	}

protected:
	void keyPressEvent(QKeyEvent *event) override {
		if (!activationKey(event)) {
			Ui::SettingsButton::keyPressEvent(event);
			return;
		}
		if (event->modifiers() & ~Qt::KeypadModifier) {
			event->ignore();
			return;
		}
		event->accept();
		if (!event->isAutoRepeat() && isEnabled() && !isDisabled()) {
			clicked(Qt::NoModifier, Qt::LeftButton);
		}
	}
	void keyReleaseEvent(QKeyEvent *event) override {
		if (!activationKey(event)) {
			Ui::SettingsButton::keyReleaseEvent(event);
			return;
		}
		event->setAccepted(!(event->modifiers() & ~Qt::KeypadModifier));
	}
	void focusInEvent(QFocusEvent *event) override {
		Ui::SettingsButton::focusInEvent(event);
		_box->scrollToWidget(this);
		update();
	}
	void focusOutEvent(QFocusEvent *event) override {
		Ui::SettingsButton::focusOutEvent(event);
		update();
	}
	void paintEvent(QPaintEvent *event) override {
		Ui::SettingsButton::paintEvent(event);
		if (!hasFocus()) {
			return;
		}
		auto painter = QPainter(this);
		const auto inset = st::lineWidth / 2.;
		painter.setPen(QPen(st::activeButtonBg->c, st::lineWidth));
		painter.drawRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset));
	}

private:
	[[nodiscard]] static bool activationKey(not_null<QKeyEvent*> event) {
		const auto key = event->key();
		return (key == Qt::Key_Return)
			|| (key == Qt::Key_Enter)
			|| (key == Qt::Key_Space);
	}

	const not_null<Ui::GenericBox*> _box;
};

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
	void showLibrary(bool deleted);
	void showFolder(QString folder);
	void nameFolder(QString folder);
	void movePlaylist();
	void showDetail(const QString &id);
	void name(bool rename);
	void edit(PlaylistAccountEdit request);
	void add(const QString &id);
	void play(std::optional<uint64_t> documentId = std::nullopt);
	void playbackChanged(PlaylistPlaybackStatus status);
	void updateSongPlayback();
	void reorder(std::vector<uint64_t> documentIds);
	void verifySelectedDownload();
	void label(rpl::producer<QString> text);
	Ui::SettingsButton *button(rpl::producer<QString> text, Fn<void()> callback);
	void pages(size_t count);

	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _window;
	base::weak_ptr<Main::Session> _session;
	AccountKey _account;
	std::optional<AccountRoutingSnapshot> _route;
	std::vector<PlaylistMessage> _messages;
	std::optional<PlaylistStoreRead> _snapshot;
	std::optional<PlaylistUndoRecord> _undo;
	PlaylistPlaybackStatus _playback;
	QPointer<Ui::SettingsButton> _retry;
	QPointer<PlaylistSongList> _songList;
	QString _playlistId;
	QString _folder;
	not_null<Ui::FlatLabel*> _status;
	not_null<Ui::FlatLabel*> _playbackLabel;
	not_null<Ui::VerticalLayout*> _rows;
	uint64_t _generation = 0;
	uint64_t _downloadGeneration = 0;
	std::set<uint64_t> _verifiedDownloads;
	size_t _page = 0;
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
	_box->setTitle(!_messages.empty()
		? tr::lng_purple_playlists_add() : tr::lng_purple_playlists_title());
	_box->setWidth(st::boxWideWidth);
	const auto weak = base::make_weak(this);
	_box->boxClosing() | rpl::on_next([=] {
		if (const auto self = weak.get()) {
			self->_closed = true;
			++self->_generation;
			if (self->_songList) self->_songList->cancelInteraction();
		}
	}, _box->lifetime());
	_box->addButton(tr::lng_close(), [box = _box] { box->closeBox(); });
	_box->addButton(tr::lng_purple_playlists_refresh(), [=] {
		if (const auto self = weak.get()) self->load();
	});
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

Ui::SettingsButton *PlaylistView::button(
		rpl::producer<QString> text,
		Fn<void()> callback) {
	const auto result = _rows->add(object_ptr<PlaylistActionButton>(
		_rows, _box, std::move(text)));
	result->setClickedCallback(std::move(callback));
	return result;
}

void PlaylistView::pages(size_t count) {
	const auto weak = base::make_weak(this);
	if (_page > 0) {
		button(tr::lng_purple_playlists_previous_page(), [=] {
			if (const auto self = weak.get()) {
				--self->_page;
				self->load();
			}
		});
	}
	if ((_page + 1) * kPageSize < count) {
		button(tr::lng_purple_playlists_next_page(), [=] {
			if (const auto self = weak.get()) {
				++self->_page;
				self->load();
			}
		});
	}
}

void PlaylistView::render() {
	if (_songList) {
		_selectedSong = _songList->selectedDocument();
		_songScrollTop = _songList->scrollTop();
		_songList->cancelInteraction();
	}
	_songList = nullptr;
	_retry = nullptr;
	_rows->clear();
	playbackChanged(_playback);
	_rows->setEnabled(true);
	if (!_snapshot) {
		return;
	}
	const auto weak = base::make_weak(this);
	const auto &library = *_snapshot->library;
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	const auto hyper = HyperFolderId();
	if (!folders || (_folder != hyper && !folders->names.contains(_folder))) {
		_folder.clear();
	}
	if (_playlistId.isEmpty()) {
		if (_folder != hyper) {
			button(tr::lng_purple_playlists_new(), [=] {
				if (const auto self = weak.get()) self->name(false);
			});
		}
		if (!_deleted && folders && _messages.empty()) {
			if (_folder.isEmpty()) {
				if (_messages.empty()) {
					button(tr::lng_filters_new(), [=] {
						if (const auto self = weak.get()) self->nameFolder({});
					});
				}
				auto ordered = std::vector<std::pair<QString, QString>>();
				for (const auto &[id, title] : folders->names) ordered.emplace_back(title, id);
				std::sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) {
					return a.first.localeAwareCompare(b.first) < 0;
				});
				for (const auto &[title, id] : ordered) {
					button(rpl::single(title), [=] {
						if (const auto self = weak.get()) self->showFolder(id);
					});
				}
				button(rpl::single(u"Hyper"_q), [=] {
					if (const auto self = weak.get()) self->showFolder(hyper);
				});
			} else {
				const auto folder = _folder;
				button(tr::lng_purple_playlists_back(), [=] {
					if (const auto self = weak.get()) self->showFolder({});
				});
				label(rpl::single(folder == hyper ? u"Hyper"_q : folders->names.at(folder)));
				if (_messages.empty() && folder != hyper) {
					button(tr::lng_filters_context_edit(), [=] {
						if (const auto self = weak.get()) self->nameFolder(folder);
					});
					button(tr::lng_purple_playlist_remove_folder(), [=] {
						const auto self = weak.get();
						if (!self || !self->current() || self->_busy) return;
						self->_window.get()->show(Ui::MakeConfirmBox({
							.text = tr::lng_purple_playlist_remove_folder_confirm(tr::now),
							.confirmed = [=](Fn<void()> close) {
								close();
								if (const auto live = weak.get()) {
									live->edit({
										.kind = PlaylistAccountEditKind::RemoveFolder,
										.folderId = folder,
									});
								}
							},
							.confirmText = tr::lng_purple_playlist_remove_folder(),
						}));
					});
				}
			}
		}
		if (_messages.empty()) {
			button(_deleted ? tr::lng_purple_playlists_title() : tr::lng_purple_playlists_deleted(), [=] {
				if (const auto self = weak.get()) self->showLibrary(!self->_deleted);
			});
		}
		auto entries = ListVisiblePlaylists(library, _snapshot->state->recentUse);
		const auto liked = LikedPlaylistId();
		if (!_deleted && folders && _messages.empty()) {
			std::erase_if(entries, [&](const auto &entry) {
				if (entry.id == liked) return !_folder.isEmpty();
				const auto i = folders->placements.find(entry.id);
				return i == folders->placements.end() ? !_folder.isEmpty() : i->second != _folder;
			});
		}
		std::stable_partition(entries.begin(), entries.end(), [&](const auto &entry) {
			return entry.id == liked;
		});
		if (_deleted) {
			entries.clear();
			for (const auto &[id, playlist] : library.playlists) {
				if (!playlist.isPartial() && playlist.deleted->value) {
					entries.push_back({ id, playlist.title->value });
				}
			}
		}
		_page = std::min(_page, entries.empty() ? size_t(0) : (entries.size() - 1) / kPageSize);
		const auto stop = std::min(entries.size(), (_page + 1) * kPageSize);
		if (entries.empty()) label(tr::lng_purple_playlists_empty());
		for (auto i = _page * kPageSize; i < stop; ++i) {
			const auto entry = entries[i];
			auto text = PlaylistTitle(entry.id, entry.title);
			if (!_deleted) text += u" ("_q + QString::number(qulonglong(entry.visibleSongCount)) + u")"_q;
			if (!_messages.empty()) {
				const auto &playlist = library.playlists.at(entry.id);
				const auto contains = std::ranges::all_of(_messages, [&](const PlaylistMessage &message) {
					const auto song = playlist.songs->find(message.documentId);
					return song != end(*playlist.songs) && bool(song->second.value.source);
				});
				if (contains) {
					text = tr::lng_purple_playlists_contains(tr::now, lt_name, text);
				}
			}
			button(rpl::single(text), [=] {
				const auto self = weak.get();
				if (!self) return;
				if (!self->_messages.empty()) self->add(entry.id);
				else if (self->_deleted) self->edit({ .kind = PlaylistAccountEditKind::Restore, .playlistId = entry.id });
				else self->showDetail(entry.id);
			});
		}
		pages(entries.size());
	} else {
		button(tr::lng_purple_playlists_back(), [=] {
			if (const auto self = weak.get()) self->showLibrary(false);
		});
		const auto i = library.playlists.find(_playlistId);
		if (i == end(library.playlists) || i->second.isPartial() || i->second.deleted->value) {
			label(tr::lng_purple_playlists_not_found());
			return;
		}
		const auto &playlist = i->second;
		const auto builtIn = (_playlistId == LikedPlaylistId());
		label(rpl::single(PlaylistTitle(_playlistId, playlist.title->value)));
		const auto songs = PlaylistVisibleSongIds(playlist);
		button(tr::lng_purple_playlist_downloads(), [weak] {
			const auto self = weak.get();
			if (!self || !self->current() || self->_busy) return;
			ShowPlaylistDownloadsBox(self->_window.get(), self->_playlistId, [weak] {
				if (const auto self = weak.get()) self->load();
			});
		});
		button(tr::lng_purple_playlists_play(), [=] {
			if (const auto self = weak.get()) self->play();
		})->setDisabled(songs.empty());
		button(tr::lng_audio_player_shuffle(), [=] {
			const auto self = weak.get();
			if (!self || !self->current() || self->_busy) return;
			Core::App().settings().setPlayerOrderMode(Media::OrderMode::Shuffle);
			if (const auto live = weak.get()) live->play();
		})->setDisabled(songs.empty());
		_retry = button(tr::lng_purple_playlists_retry(), [=] {
			const auto self = weak.get();
			if (self && self->current()
				&& self->_playback.playlistId == self->_playlistId
				&& self->_playback.phase == PlaylistPlaybackPhase::RetryRequired) {
				RetryAccountPlaylistPlayback(self->_session.get());
			}
		});
		playbackChanged(_playback);
		if (!builtIn) button(tr::lng_purple_playlists_rename(), [=] {
			if (const auto self = weak.get()) self->name(true);
		});
		if (folders && !builtIn) {
			button(tr::lng_purple_playlist_move_to_folder(), [=] {
				if (const auto self = weak.get()) self->movePlaylist();
			});
		}
		button(tr::lng_purple_playlists_copy(), [=] {
			if (const auto self = weak.get()) {
				self->edit({ .kind = PlaylistAccountEditKind::Copy, .entropy = Entropy(), .source = playlist });
			}
		});
		if (!builtIn) button(tr::lng_purple_playlists_delete(), [=] {
			if (const auto self = weak.get()) {
				self->edit({ .kind = PlaylistAccountEditKind::Delete, .playlistId = self->_playlistId });
			}
		});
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
			label(tr::lng_purple_playlists_list_help());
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
			button(tr::lng_link_move_up(), [weak] {
				if (const auto self = weak.get()) {
					if (self->current() && !self->_busy && self->_songList) self->_songList->moveSelected(-1);
				}
			});
			button(tr::lng_link_move_down(), [weak] {
				if (const auto self = weak.get()) {
					if (self->current() && !self->_busy && self->_songList) self->_songList->moveSelected(1);
				}
			});
			button(tr::lng_purple_playlists_remove(), [weak] {
				const auto self = weak.get();
				if (!self || !self->current() || self->_busy || !self->_songList) return;
				const auto id = self->_songList->selectedDocument();
				if (id) self->edit({
					.kind = PlaylistAccountEditKind::RemoveSongs,
					.playlistId = self->_playlistId,
					.documentIds = { id },
				});
			});
			_songList->setVerifiedDownloads(_verifiedDownloads);
			button(tr::lng_purple_playlist_check_download(), [weak] {
				if (const auto self = weak.get()) self->verifySelectedDownload();
			});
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
	}
	if (_undo && _undo->hasUndo()) {
		button(tr::lng_purple_playlists_undo(), [=] {
			if (const auto self = weak.get()) {
				self->edit({ .kind = PlaylistAccountEditKind::Undo, .undo = *self->_undo });
			}
		});
	}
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
	_page = 0;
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
		box->setTitle(folder.isEmpty() ? tr::lng_filters_new() : tr::lng_filters_edit());
		const auto field = box->addRow(object_ptr<Ui::InputField>(box,
			st::defaultInputField, Ui::InputField::Mode::SingleLine, tr::lng_filters_new_name()));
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

void PlaylistView::movePlaylist() {
	if (!current() || _busy || !_snapshot || _playlistId.isEmpty()) return;
	const auto folders = ReadPlaylistFolders(*_snapshot->state);
	if (!folders) return;
	auto ids = std::vector<QString>{ QString() };
	auto labels = std::vector<QString>{ tr::lng_purple_playlist_top_level(tr::now) };
	const auto playlistId = _playlistId;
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
				if (const auto self = weak.get(); self && self->_playlistId == playlistId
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
	_page = 0;
	playbackChanged(_playback);
	load(true);
}

void PlaylistView::name(bool rename) {
	if (!current() || _busy || !_snapshot) return;
	const auto weak = base::make_weak(this);
	const auto id = _playlistId;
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
			self->_page = 0;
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
	if (_retry) {
		_retry->setDisabled(_playback.playlistId != _playlistId
			|| _playback.phase != PlaylistPlaybackPhase::RetryRequired);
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
