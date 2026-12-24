/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_transcripts.h"

#include "purple/hooks/transcripts.h"
#include "purple/purple_copy.h"
#include "purple/purple_recording_crypt.h"
#include "purple/purple_recording_store.h"
#include "purple/purple_transcript_book.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "crl/crl_object_on_queue.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "speech/speech_recognizer.h"
#include "speech/speech_transcriber.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/popup_menu.h"

#include "styles/style_menu_icons.h"

#include <QtCore/QDir>

namespace Purple {
namespace {

using Entry = Api::Transcribes::Entry;

struct Worker {
	std::deque<FullMsgId> queue;
	std::unique_ptr<Speech::Transcriber> transcriber;
	Entry entry;
};

struct Shelf {
	TranscriptBook book;
	base::flat_map<not_null<Main::Session*>, std::unique_ptr<Worker>> workers;
	rpl::lifetime lifetime;
	bool loaded = false;
	bool failed = false;
};

[[nodiscard]] Shelf &TheShelf() {
	static auto result = Shelf();
	return result;
}

[[nodiscard]] crl::queue &Writes() {
	static const auto result = new crl::queue();
	return *result;
}

[[nodiscard]] QString Directory() {
	const auto name = cDataFile();
	return cWorkingDir() + u"tdata/purple/transcripts"_q
		+ ((name == u"data"_q) ? QString() : (u"-"_q + name))
		+ '/';
}

[[nodiscard]] std::filesystem::path BookPath() {
	return std::filesystem::path(
		(Directory() + u"transcripts.prc"_q).toStdU16String());
}

[[nodiscard]] bool SetAside(const std::filesystem::path &path) {
	auto aside = path;
	aside += ".bad";
	auto error = std::error_code();
	std::filesystem::rename(path, aside, error);
	return !error;
}

[[nodiscard]] bool EnsureLoaded() {
	auto &shelf = TheShelf();
	if (shelf.loaded || shelf.failed) {
		return shelf.loaded;
	}
	const auto key = RecordingKey();
	if (!key) {
		return false;
	}
	const auto path = BookPath();
	auto status = RecordingCrypt::OpenStatus::Missing;
	const auto bytes = RecordingCrypt::ReadWhole(path, key, &status);
	auto book = bytes
		? TranscriptBook::Decode(QByteArray(
			reinterpret_cast<const char*>(bytes->data()),
			qsizetype(bytes->size())))
		: std::nullopt;
	if (book) {
		shelf.book = std::move(*book);
	} else if (status != RecordingCrypt::OpenStatus::Missing) {
		LOG(("Purple Transcripts: the file did not read cleanly (%1)."
			).arg(int(status)));
		if (!SetAside(path)) {
			shelf.failed = true;
			return false;
		}
	}
	shelf.loaded = true;
	return true;
}

void Save() {
	auto &book = TheShelf().book;
	book.removeExpired(base::unixtime::now());
	Writes().async([bytes = book.encode(), key = RecordingKey()] {
		QDir().mkpath(Directory());
		const auto saved = key && RecordingCrypt::WriteWhole(
			BookPath(),
			key,
			RecordingRandom(),
			reinterpret_cast<const std::uint8_t*>(bytes.constData()),
			std::size_t(bytes.size()));
		if (!saved) {
			LOG(("Purple Transcripts: could not write the file."));
		}
	});
}

[[nodiscard]] TranscriptKey KeyFor(
		not_null<Main::Session*> session,
		FullMsgId id) {
	return { session->userId().bare, id.peer.value, id.msg.bare };
}

[[nodiscard]] TranscriptKey KeyFor(not_null<const HistoryItem*> item) {
	return KeyFor(&item->history()->session(), item->fullId());
}

[[nodiscard]] DocumentData *KeptDocument(not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return (document
		&& item->isRegular()
		&& !media->ttlSeconds()
		&& (document->isVoiceMessage() || document->isVideoMessage()))
		? document
		: nullptr;
}

[[nodiscard]] const Transcript *Find(not_null<const HistoryItem*> item) {
	return EnsureLoaded() ? TheShelf().book.find(KeyFor(item)) : nullptr;
}

[[nodiscard]] bool Complete(const Entry &entry) {
	return !entry.requestId
		&& !entry.pending
		&& !entry.failed
		&& !entry.result.isEmpty();
}

void Append(Entry &entry, const std::vector<Speech::Transcriber::Unit> &units) {
	const auto ms = [](float64 seconds) {
		return int(base::SafeRound(seconds * 1000.));
	};
	for (const auto &unit : units) {
		if (!entry.result.isEmpty() && !unit.join) {
			entry.result.append(QChar(' '));
		}
		const auto from = int(entry.result.size());
		entry.result.append(unit.text);
		entry.units.push_back({
			.from = from,
			.till = int(entry.result.size()),
			.startMs = ms(unit.start),
			.endMs = ms(unit.end),
		});
	}
}

[[nodiscard]] Worker *WorkerFor(not_null<Main::Session*> session) {
	const auto &workers = TheShelf().workers;
	const auto i = workers.find(session);
	return (i != end(workers)) ? i->second.get() : nullptr;
}

void Next(not_null<Main::Session*> session) {
	const auto worker = WorkerFor(session);
	if (!worker || worker->transcriber) {
		return;
	}
	while (!worker->queue.empty()) {
		const auto id = worker->queue.front();
		worker->queue.pop_front();
		const auto item = session->data().message(id);
		const auto document = item ? KeptDocument(item) : nullptr;
		if (!document
			|| !document->isVoiceMessage()
			|| Find(item)
			|| !Speech::Recognizer::Ready(session)) {
			continue;
		}
		worker->entry = { .local = true };
		worker->transcriber = std::make_unique<Speech::Transcriber>(
			document,
			id,
			[=](std::vector<Speech::Transcriber::Unit> units) {
				Append(worker->entry, units);
			},
			[=](Speech::TranscriptionResult result) {
				if (result == Speech::TranscriptionResult::Done) {
					KeepTranscript(session, id, worker->entry);
				} else {
					LOG(("Purple Transcripts: a sent voice message was not"
						" transcribed (%1).").arg(int(result)));
				}
				crl::on_main(session, [=] {
					if (const auto worker = WorkerFor(session)) {
						worker->transcriber = nullptr;
						Next(session);
					}
				});
			});
		worker->transcriber->start();
		return;
	}
}

void HandleSent(
		not_null<Main::Session*> session,
		const Data::Session::IdChange &change) {
	const auto item = session->data().message(change.newId);
	const auto media = item ? item->media() : nullptr;
	const auto document = media ? media->document() : nullptr;
	const auto worker = WorkerFor(session);
	if (!worker
		|| !document
		|| !document->isVoiceMessage()
		|| item->Get<HistoryMessageForwarded>()) {
		return;
	}
	worker->queue.push_back(change.newId);
	crl::on_main(session, [=] {
		Next(session);
	});
}

void Watch(not_null<Main::Session*> session) {
	auto &workers = TheShelf().workers;
	if (!workers.emplace(session, std::make_unique<Worker>()).second) {
		return;
	}
	session->data().itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		HandleSent(session, change);
	}, session->lifetime());

	session->data().itemsAboutToBeDestroyed(
	) | rpl::on_next([=](const std::vector<not_null<HistoryItem*>> &items) {
		if (!EnsureLoaded()) {
			return;
		}
		auto changed = false;
		for (const auto &item : items) {
			changed |= TheShelf().book.remove(KeyFor(item));
		}
		if (changed) {
			Save();
		}
	}, session->lifetime());

	session->data().historyCleared(
	) | rpl::on_next([=](not_null<const History*> history) {
		const auto user = session->userId().bare;
		const auto peer = history->peer->id.value;
		if (EnsureLoaded()
			&& TheShelf().book.removeIf([=](const TranscriptKey &key) {
				return (key.user == user) && (key.peer == peer);
			})) {
			Save();
		}
	}, session->lifetime());

	const auto forget = [=] {
		TheShelf().workers.remove(session);
	};
	session->account().sessionChanges(
	) | rpl::on_next([=](Main::Session *now) {
		if (now != session) {
			forget();
		}
	}, session->lifetime());
	session->lifetime().add(forget);
}

void Refresh() {
	auto &shelf = TheShelf();
	shelf.lifetime.destroy();
	for (const auto &entry : Core::App().domain().accounts()) {
		const auto account = entry.account.get();
		account->sessionValue(
		) | rpl::on_next([](Main::Session *session) {
			if (session) {
				Watch(session);
			}
		}, shelf.lifetime);
	}
}

} // namespace

std::optional<Entry> SavedTranscript(
		not_null<HistoryItem*> item,
		bool onDevice) {
	const auto document = KeptDocument(item);
	const auto saved = document ? Find(item) : nullptr;
	if (!saved || (saved->local && !onDevice)) {
		return std::nullopt;
	}
	const auto round = document->isVideoMessage();
	auto result = Entry{
		.result = saved->text,
		.transcriptionId = saved->cloudId,
		.shown = true,
		.roundview = round,
		.round = round,
		.local = saved->local,
	};
	for (const auto &unit : saved->units) {
		result.units.push_back({
			.from = unit.from,
			.till = unit.till,
			.startMs = unit.startMs,
			.endMs = unit.endMs,
		});
	}
	return result;
}

void KeepTranscript(
		not_null<Main::Session*> session,
		FullMsgId id,
		const Entry &entry) {
	const auto item = session->data().message(id);
	if (!item
		|| session->account().loggingOut()
		|| !Complete(entry)
		|| !KeptDocument(item)
		|| !EnsureLoaded()) {
		return;
	}
	auto value = Transcript{
		.text = entry.result,
		.cloudId = entry.transcriptionId,
		.destroyAt = item->ttlDestroyAt(),
		.local = entry.local,
	};
	for (const auto &unit : entry.units) {
		value.units.push_back({
			.from = unit.from,
			.till = unit.till,
			.startMs = unit.startMs,
			.endMs = unit.endMs,
		});
	}
	if (TheShelf().book.put(KeyFor(session, id), std::move(value))) {
		Save();
	}
}

QString SavedTranscriptText(not_null<HistoryItem*> item) {
	if (!KeptDocument(item)) {
		return {};
	}
	const auto &entry = item->history()->session().api().transcribes().entry(
		item);
	const auto saved = Find(item);
	return Complete(entry) ? entry.result : saved ? saved->text : QString();
}

void AddCopyTranscriptAction(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item) {
	if (!item) {
		return;
	}
	const auto text = SavedTranscriptText(item);
	if (text.isEmpty()) {
		return;
	}
	menu->addAction(tr::lng_purple_copy_transcript(tr::now), [=] {
		SetMessageClipboard(TextForMimeData::Simple(text));
	}, &st::menuIconCopy);
}

void StartTranscripts() {
	static auto started = false;
	if (std::exchange(started, true)) {
		return;
	}
	static auto lifetime = rpl::lifetime();
	Core::App().domain().accountsChanges(
	) | rpl::on_next(Refresh, lifetime);
	Core::App().domain().activeSessionChanges(
	) | rpl::on_next([] { Refresh(); }, lifetime);
	Refresh();
}

void ForgetDeletedTranscripts(
		not_null<Main::Session*> session,
		PeerId peer,
		const QVector<MTPint> &ids) {
	if (!EnsureLoaded()) {
		return;
	}
	auto messages = base::flat_set<int64>();
	for (const auto &id : ids) {
		messages.emplace(id.v);
	}
	const auto user = session->userId().bare;
	const auto changed = TheShelf().book.removeIf([&](
			const TranscriptKey &key) {
		return (key.user == user)
			&& messages.contains(key.message)
			&& (peer
				? (key.peer == peer.value)
				: !peerIsChannel(PeerId(PeerIdHelper(key.peer))));
	});
	if (changed) {
		Save();
	}
}

void ForgetTranscriptsAtLogout(Main::Account &account) {
	const auto session = account.maybeSession();
	if (!session || !EnsureLoaded()) {
		return;
	}
	const auto user = session->userId().bare;
	if (TheShelf().book.removeIf([=](const TranscriptKey &key) {
		return (key.user == user);
	})) {
		Save();
	}
}

} // namespace Purple
