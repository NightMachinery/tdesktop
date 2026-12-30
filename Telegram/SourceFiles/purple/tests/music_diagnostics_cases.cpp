#include "core/mime_type.h"
#include "data/data_chat_filters.h"
#include "scheme.h"
#include "purple/purple_music_diagnostics.h"
#include "purple/purple_music_source_roster.h"

#include <QtCore/QCoreApplication>
#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace {

void Check(bool passed, const char *label, const QString &actual = {}) {
	if (!passed) {
		std::cerr << "FAIL: " << label;
		if (!actual.isEmpty()) {
			std::cerr << " -> " << actual.toStdString();
		}
		std::cerr << '\n';
		std::exit(1);
	}
}

Purple::MusicDiagnosticsSnapshot ReadyMusicFolder() {
	auto s = Purple::MusicDiagnosticsSnapshot();
	s.filtersLoaded = true;
	s.folderSelected = true;
	s.folderExists = true;
	s.folderName = u"Music"_q;
	s.totalChatsInFolder = 4;
	return s;
}

using Attributes = QVector<MTPDocumentAttribute>;

#include "music-song-file.inc"

MTPDocumentAttribute Audio(bool voice, const char *title, const char *performer) {
	using Flag = MTPDdocumentAttributeAudio::Flag;
	return MTP_documentAttributeAudio(
		MTP_flags(Flag::f_title | Flag::f_performer | (voice ? Flag::f_voice : Flag())),
		MTP_int(215), MTP_string(title), MTP_string(performer), MTPbytes());
}

MTPDocumentAttribute Named(const QString &name) {
	return MTP_documentAttributeFilename(MTP_string(name));
}

std::optional<SongFile> Read(Attributes attributes, const char *mime = "audio/mpeg", int date = 1) {
	const auto document = MTP_document(MTP_flags(0), MTP_long(7), MTP_long(1),
		MTP_bytes(), MTP_int(date), MTP_string(mime), MTP_long(1000),
		MTPVector<MTPPhotoSize>(), MTPVector<MTPVideoSize>(), MTP_int(2),
		MTP_vector<MTPDocumentAttribute>(std::move(attributes)));
	return ReadSongFile(document.c_document());
}

} // namespace

int main(int argc, char **argv) {
	const auto app = QCoreApplication(argc, argv);

	{
		const auto song = Read({ Audio(false, "Title", "Artist"), Named(u"a.mp3"_q) });
		Check(song && song->title == u"Title"_q && song->performer == u"Artist"_q
			&& song->name == u"a.mp3"_q && song->seconds == 215, "a song keeps its details");
		Check(Read({ Named(u"a.mp3"_q), Audio(false, "T", "A") }).has_value(), "attribute order is free");
		Check(Read({ Audio(false, "T", "A") }).has_value(), "a song needs no file name");
		Check(!Read({ Audio(true, "T", "A") }), "a voice message is no song");
		Check(!Read({ Named(u"a.mp3"_q) }), "a file without audio details is no song");
		Check(!Read({ MTP_documentAttributeAnimated(), Audio(false, "T", "A") }), "the first type wins");
		Check(Read({ Audio(false, "T", "A"), MTP_documentAttributeAnimated() }).has_value(), "a later type is ignored");
		Check(!Read({ Audio(false, "T", "A") }, "audio/mpeg", 0), "a file without a date is skipped");
		const auto renamed = Read({ Audio(false, "T", "A"), Named(u"a.exe"_q) });
		Check(renamed && renamed->name.startsWith(u"a.exe."_q), "another name gets the audio extension",
			renamed ? renamed->name : QString());
		Check(!Read({ Audio(false, "T", "A"), Named(u"a.exe"_q) }, "application/x-unknown"), "a disguised file is no song");
		const auto marked = Read({ Audio(false, "T", "A"), Named(u"a"_q + QChar(0x202E) + u"b.mp3"_q) });
		Check(marked && marked->name == u"a_b.mp3"_q, "direction marks are replaced");
	}

	{
		auto s = ReadyMusicFolder();
		s.scanning = true;
		Check(Purple::MusicStatusText(s).isEmpty(), "progress uses the rail");
		s.retrySeconds = 12;
		s.chatsToScan = 4;
		Check(Purple::MusicStatusText(s).contains(u"12 s"_q), "retry remains visible");
		s.transientNotice = u"Saved"_q;
		Check(Purple::MusicStatusText(s) == s.transientNotice, "notice wins");
	}

	{
		auto clock = qint64(4000);
		auto pacer = Purple::MusicScanPacer();
		pacer.sent(clock);
		Check(pacer.delay(clock) == 350, "normal pages are paced");
		const auto wait = pacer.retry(clock, 420, u"FLOOD_WAIT_12"_q);
		Check(wait == 12000, "server deadline is exact");
		clock += 11999;
		Check(pacer.delay(clock) == 1 && pacer.retrySeconds(clock) == 1,
			"no other page starts before the server deadline");
		auto restarted = Purple::MusicScanPacer();
		restarted.restore(clock, pacer.delay(clock));
		Check(restarted.delay(clock) == 1, "restart respects the remaining wait");
		++clock;
		Check(!restarted.delay(clock) && !pacer.delay(clock),
			"the queue can resume at the deadline");
		for (auto attempt = 0; attempt != 8; ++attempt) {
			const auto base = 1000 << attempt;
			const auto delay = pacer.retry(clock, 500, u"INTERNAL"_q);
			Check(delay >= base && delay < base * 5 / 4,
				"temporary failure uses bounded exponential backoff with jitter");
			clock += delay;
		}
		Check(!pacer.retry(clock, 500, u"INTERNAL"_q),
			"persistent transient failure eventually lets the queue move on");
		Check(!pacer.retry(clock, 400, u"CHANNEL_PRIVATE"_q),
			"permanent failure is not retried");
	}

	// 1. Explicit-only Music folders (no category flags) must not block on
	// main/archive dialog list loading.
	using Flag = Data::ChatFilter::Flag;
	Check(!Purple::MusicFilterNeedsDialogLists(Flag(0)),
		"explicit-only folder does not require full dialog lists");
	Check(!Purple::MusicFilterNeedsDialogLists(Flag::Chatlist | Flag::NoArchived),
		"chatlist folder without category flags does not require full dialog lists");
	Check(Purple::MusicFilterNeedsDialogLists(Flag::Channels),
		"category-flagged folder requires dialog lists");
	Check(Purple::MusicFilterNeedsDialogLists(Flag::Groups | Flag::NoArchived),
		"groups folder requires dialog lists");

	// 2. Folder not loaded / offline / not selected / deleted folder.
	{
		auto s = Purple::MusicDiagnosticsSnapshot();
		const auto loading = Purple::DescribeMusicState(s);
		Check(loading.contains(u"chat folders"_q, Qt::CaseInsensitive), "folders loading", loading);
		s.offline = true;
		const auto offlineFolders = Purple::DescribeMusicState(s);
		Check(offlineFolders.contains(u"Offline"_q) && offlineFolders.contains(u"folders"_q),
			"offline waiting for folders", offlineFolders);
	}
	{
		auto s = Purple::MusicDiagnosticsSnapshot();
		s.filtersLoaded = true;
		const auto choose = Purple::DescribeMusicState(s);
		Check(choose.contains(u"Choose a chat folder"_q), "no folder selected", choose);
		s.folderSelected = true;
		s.folderExists = false;
		const auto missing = Purple::DescribeMusicState(s);
		Check(missing.contains(u"no longer available"_q), "deleted folder explained", missing);
	}

	// 3. Waiting for main and/or archive dialog lists with counts and offline notice.
	{
		auto s = ReadyMusicFolder();
		s.waitingMainDialogs = true;
		s.waitingArchiveDialogs = true;
		s.loadedMainDialogs = 120;
		s.loadedArchiveDialogs = 20;
		const auto text = Purple::DescribeMusicState(s);
		Check(text.contains(u"main chat list (120 loaded)"_q)
			&& text.contains(u"archived chats (20 loaded)"_q)
			&& text.contains(u"\"Music\""_q),
			"waiting dialog lists reports both counts and folder", text);
		s.offline = true;
		const auto offlineText = Purple::DescribeMusicState(s);
		Check(offlineText.startsWith(u"Offline."_q), "waiting dialog lists shows offline", offlineText);
	}

	// 4. Local index open/read error shows concrete reason.
	{
		auto s = ReadyMusicFolder();
		s.indexError = u"library.sqlite failed ownership or 0600/0700 privacy check"_q;
		const auto text = Purple::DescribeMusicState(s);
		Check(text.contains(s.indexError) && text.contains(u"Could not open the music library"_q),
			"index error reports exact reason", text);
	}

	// 5. Empty folder (no chats in scope).
	{
		auto s = ReadyMusicFolder();
		s.totalChatsInFolder = 0;
		const auto empty = Purple::DescribeMusicState(s);
		Check(empty.contains(u"No chats in \"Music\""_q), "empty folder explained", empty);
	}

	// 6. Scanning progress with counts and offline pause.
	{
		auto s = ReadyMusicFolder();
		s.totalChatsInFolder = 5;
		s.scanning = true;
		s.chatsToScan = 5;
		s.chatsScanned = 2;
		s.tracksIndexedInScan = 14;
		const auto progress = Purple::DescribeMusicState(s);
		Check(progress.contains(u"2/5 chats scanned"_q)
			&& progress.contains(u"14 tracks found"_q),
			"scanning progress reports counts", progress);
		s.retrySeconds = 12;
		Check(Purple::DescribeMusicState(s) == u"Indexing 2 of 5, continues in 12 s"_q,
			"wait shows progress without reporting a failed chat");
		s.offline = true;
		const auto paused = Purple::DescribeMusicState(s);
		Check(paused.contains(u"Offline (paused)"_q), "offline scanning state", paused);
	}

	// 7. Reproduces blank-screen bug: scan finishes with 0 tracks must NOT be empty string.
	{
		auto s = ReadyMusicFolder();
		s.scanning = false;
		s.displayedTracks = 0;
		s.totalIndexedTracks = 0;
		const auto text = Purple::DescribeMusicState(s);
		Check(!text.isEmpty() && text.contains(u"0 tracks indexed across 4 chats"_q),
			"finished empty scan explains zero tracks instead of blank screen", text);
	}

	// 8. Filtered out by search query reports filter and indexed track count.
	{
		auto s = ReadyMusicFolder();
		s.displayedTracks = 0;
		s.totalIndexedTracks = 87;
		s.searchQuery = u"bach cello"_q;
		const auto filtered = Purple::DescribeMusicState(s);
		Check(filtered.contains(u"\"bach cello\""_q)
			&& filtered.contains(u"87 indexed tracks"_q),
			"search filter empty state shows filter and total count", filtered);
	}

	// 9. Server search error & offline search error & local write error.
	{
		auto s = ReadyMusicFolder();
		s.chatsToScan = 4;
		s.chatsFailed = 2;
		s.serverSearchErrors = 2;
		s.lastServerError = u"CHANNEL_PRIVATE"_q;
		s.scanIncomplete = true;
		const auto err = Purple::DescribeMusicState(s);
		Check(err.contains(u"Server search failed for 2 of 4 chats"_q)
			&& err.contains(u"CHANNEL_PRIVATE"_q),
			"server search error reports count and error code", err);

		s.offline = true;
		const auto offErr = Purple::DescribeMusicState(s);
		Check(offErr.startsWith(u"Offline."_q) && offErr.contains(u"CHANNEL_PRIVATE"_q),
			"offline search error reports offline and code", offErr);

		s.offline = false;
		s.serverSearchErrors = 0;
		s.localWriteErrors = 1;
		s.chatsFailed = 1;
		const auto writeErr = Purple::DescribeMusicState(s);
		Check(writeErr.contains(u"Could not save indexed tracks for 1 of 4 chats"_q),
			"local write error reported distinctly", writeErr);
	}

	// 10. All inspected audio messages skipped during qualification/metadata parsing.
	{
		auto s = ReadyMusicFolder();
		s.messagesInspected = 12;
		s.skippedProtected = 7;
		s.skippedUnsupported = 3;
		s.skippedInvalid = 2;
		const auto skipped = Purple::DescribeMusicState(s);
		Check(skipped.contains(u"12 audio messages inspected"_q)
			&& skipped.contains(u"7 protected"_q)
			&& skipped.contains(u"3 unsupported audio"_q)
			&& skipped.contains(u"2 invalid metadata"_q),
			"skipped tracks report counts and reasons", skipped);
	}

	// 11. Healthy non-empty list stays clean without a status banner.
	{
		auto s = ReadyMusicFolder();
		s.displayedTracks = 10;
		s.totalIndexedTracks = 10;
		Check(Purple::DescribeMusicState(s).isEmpty(), "healthy non-empty list has no status banner");
	}

	// 12. User-controlled strings with QString placeholders (%1/%2/%3) must not corrupt formatting.
	{
		auto s = ReadyMusicFolder();
		s.folderName = u"100%2"_q;
		s.displayedTracks = 0;
		s.totalIndexedTracks = 12;
		s.searchQuery = u"%1 %3"_q;
		const auto filtered = Purple::DescribeMusicState(s);
		Check(filtered == u"No tracks match \"%1 %3\" (filtered out 12 indexed tracks in \"100%2\")."_q,
			"placeholder tokens in query and folder stay literal when filtered", filtered);

		s.totalIndexedTracks = 0;
		const auto emptyQuery = Purple::DescribeMusicState(s);
		Check(emptyQuery == u"No tracks match \"%1 %3\" (0 tracks indexed across 4 chats in \"100%2\")."_q,
			"placeholder tokens in query and folder stay literal with 0 tracks", emptyQuery);

		s.searchQuery.clear();
		s.chatsToScan = 4;
		s.chatsFailed = 1;
		s.serverSearchErrors = 1;
		s.lastServerError = u"ERR_%1"_q;
		s.scanIncomplete = true;
		const auto err = Purple::DescribeMusicState(s);
		Check(err == u"Server search failed for 1 of 4 chats in \"100%2\": ERR_%1. Refresh to try again."_q,
			"placeholder tokens in folder and error stay literal", err);
	}

	std::cout << "Music diagnostics and roster checks passed\n";
	return 0;
}
