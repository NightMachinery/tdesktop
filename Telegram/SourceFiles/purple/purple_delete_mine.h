#pragma once

#include "purple/purple_delete_mine_plan.h"

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace Purple {

enum class DeleteMinePhase {
	Idle,
	Running,
	Waiting,
	Stopping,
	Deleted,
	Stopped,
	Failed,
};

struct DeleteMineProgress {
	PeerData *peer = nullptr;
	int total = 0;
	int deleted = 0;
	int remaining = -1;
	DeleteMinePhase phase = DeleteMinePhase::Idle;

	[[nodiscard]] bool active() const {
		return phase == DeleteMinePhase::Running
			|| phase == DeleteMinePhase::Waiting
			|| phase == DeleteMinePhase::Stopping;
	}
};

struct DeleteMineRequest {
	not_null<PeerData*> peer;
	DeleteMineRange range;
	DeleteMinePath path = DeleteMinePath::GroupBatch;
	int count = 0;
	bool removeReactions = false;
};

[[nodiscard]] bool CanDeleteMine(PeerData *peer);
[[nodiscard]] bool CanDeleteMineReactions(not_null<PeerData*> peer);
[[nodiscard]] DeleteMinePath DeleteMineMethod(
	not_null<PeerData*> peer,
	DeleteMineRange range);

void CountDeleteMine(
	not_null<QObject*> owner,
	not_null<PeerData*> peer,
	DeleteMineRange range,
	bool stopAtFirst,
	Fn<void(int)> done,
	Fn<void()> fail);

[[nodiscard]] DeleteMineProgress DeleteMineCurrent(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<DeleteMineProgress> DeleteMineUpdates(
	not_null<Main::Session*> session);
[[nodiscard]] bool HasQueuedDeleteMine(not_null<Main::Session*> session);
[[nodiscard]] bool SubmitDeleteMine(DeleteMineRequest request, bool canQueue);
void CancelDeleteMine(not_null<Main::Session*> session);

void AddDeleteMineMenuAction(
	not_null<Window::SessionController*> controller,
	const Dialogs::EntryState &activeChat,
	not_null<Ui::PopupMenu*> menu);
void ShowDeleteMine(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);

void AttachDeleteMineStrip(
	not_null<Ui::RpWidget*> parent,
	not_null<Window::SessionController*> controller,
	Fn<void()> relayout);
[[nodiscard]] int DeleteMineStripHeight(not_null<const Ui::RpWidget*> parent);
void PlaceDeleteMineStrip(
	not_null<Ui::RpWidget*> parent,
	int left,
	int top,
	int width);

} // namespace Purple
