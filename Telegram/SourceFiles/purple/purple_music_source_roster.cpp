#include "purple/purple_music_source_roster.h"

#include "data/data_channel.h"
#include "data/data_chat_filters.h"
#include "data/data_folder.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "main/main_session.h"
#include "purple/purple_music_index_service.h"

#include <optional>
#include <set>
#include <vector>

namespace Purple {

MusicSourceRosterResult InspectMusicSourceRoster(
		Data::Session &data,
		const Data::ChatFilter &filter) {
	auto result = MusicSourceRosterResult();
	const auto archive = data.folderLoaded(Data::Folder::kId);
	result.loadedMainDialogs = int(data.chatsList(nullptr)->indexed()->size());
	result.loadedArchiveDialogs = archive
		? int(data.chatsList(archive)->indexed()->size())
		: 0;
	const auto needsDialogs = MusicFilterNeedsDialogLists(filter.flags());
	const auto includeArchive = needsDialogs
		&& archive
		&& !(filter.flags() & Data::ChatFilter::Flag::NoArchived);
	if (needsDialogs) {
		result.waitingMainDialogs = !data.chatsListLoaded();
		result.waitingArchiveDialogs = includeArchive
			&& !data.chatsListLoaded(archive);
		if (result.waitingMainDialogs || result.waitingArchiveDialogs) {
			return result;
		}
	}
	auto peers = std::set<quint64>();
	const auto excluded = MusicExcludedChats(&data.session());
	const auto add = [&](not_null<History*> history) {
		if (!filter.contains(history, true, true)
			|| ranges::contains(excluded, history->peer->id.value)) {
			return;
		}
		peers.emplace(history->peer->id.value);
		if (const auto migrated = history->migrateFrom()) {
			peers.emplace(migrated->peer->id.value);
		}
	};
	const auto addList = [&](Data::Folder *folder) {
		for (const auto row : *data.chatsList(folder)->indexed()) {
			if (const auto history = row->history()) {
				add(history);
			}
		}
	};
	if (needsDialogs) {
		addList(nullptr);
		if (includeArchive) addList(archive);
		// A Work Mode preset with hide_everywhere removes chats from chatsList(),
		// so inspect loaded histories too and let Music ignore Work Mode.
		const auto addHiddenFromChatList = [&](not_null<PeerData*> peer) {
			const auto history = data.historyLoaded(peer);
			if (!history || !history->purpleHiddenFromChatList()
				|| peer->migrateTo() || !history->folderKnown()) {
				return;
			}
			if (history->folder() && !includeArchive) return;
			if (const auto channel = peer->asChannel(); channel && channel->haveLeft()) {
				return;
			}
			add(history);
		};
		data.enumerateUsers([&](not_null<UserData*> user) { addHiddenFromChatList(user); });
		data.enumerateGroups([&](not_null<PeerData*> peer) { addHiddenFromChatList(peer); });
		data.enumerateBroadcasts([&](not_null<ChannelData*> channel) { addHiddenFromChatList(channel); });
	}
	for (const auto history : filter.always()) {
		add(history);
	}
	result.ready = true;
	result.peers.assign(peers.begin(), peers.end());
	return result;
}

std::optional<std::vector<quint64>> CaptureMusicSourceRoster(
		Data::Session &data,
		const Data::ChatFilter &filter) {
	auto inspected = InspectMusicSourceRoster(data, filter);
	if (!inspected.ready) {
		return std::nullopt;
	}
	return std::move(inspected.peers);
}

} // namespace Purple
