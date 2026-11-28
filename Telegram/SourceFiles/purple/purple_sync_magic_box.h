#pragma once

#include "purple/purple_sync_magic_chat.h"

namespace Main { class Session; }
namespace Ui {
class GenericBox;
class Show;
} // namespace Ui

namespace Purple {

class SyncPage;

[[nodiscard]] QString SyncMagicProblemText(SyncChatProblem problem);
[[nodiscard]] QString SyncMagicChatCaption(
	not_null<Main::Session*> session,
	const SyncMagicFrame &frame);
[[nodiscard]] QString SyncMagicStatusText(
	not_null<Main::Session*> session,
	const SyncMagicFrame &frame);
void AcknowledgeSyncMagicProblem(
	not_null<Main::Session*> session,
	const SyncMagicFrame &frame);
// Shows a new problem once in the active window of that session, linking to the Sync chat box.
void ToastSyncMagicProblem(not_null<Main::Session*> session);
void NoticeUnlinkedSyncSettings(not_null<Main::Session*> session);

void BuildSyncMagicPage(
	not_null<SyncPage*> box,
	not_null<Main::Session*> session,
	Fn<bool()> current);

void SyncMagicChatBox(
	not_null<Ui::GenericBox*> box,
	not_null<Main::Session*> session,
	Fn<bool()> current);

} // namespace Purple
