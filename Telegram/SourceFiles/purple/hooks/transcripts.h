/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_transcribes.h"

class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Purple {

[[nodiscard]] std::optional<Api::Transcribes::Entry> SavedTranscript(
	not_null<HistoryItem*> item,
	bool onDevice);
void KeepTranscript(
	not_null<Main::Session*> session,
	FullMsgId id,
	const Api::Transcribes::Entry &entry);
void AddCopyTranscriptAction(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item);

} // namespace Purple
