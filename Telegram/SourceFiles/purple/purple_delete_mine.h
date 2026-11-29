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
	DeleteMineRules rules;
	int topicRoot = 0;
	int newestId = 0;
	bool localFilter = false;
};

struct DeleteMineExample {
	int id = 0;
	int date = 0;
	uint64 album = 0;
	int duration = 0;
	std::optional<DeleteMineKind> kind;
	DeleteMineOrigin origin = DeleteMineOrigin::Written;
	QString text;
	QString source;
};

struct DeleteMineScan {
	int count = 0;
	int newestId = 0;
	bool localFilter = false;
	std::vector<DeleteMineExample> examples;
};

[[nodiscard]] bool CanDeleteMine(PeerData *peer);
[[nodiscard]] bool CanDeleteMineReactions(not_null<PeerData*> peer);
[[nodiscard]] DeleteMinePath DeleteMineMethod(const DeleteMineRequest &request);

void CountDeleteMine(
	not_null<QObject*> owner,
	DeleteMineRequest filter,
	bool stopAtFirst,
	Fn<void(int)> done,
	Fn<void()> fail);
void PreviewDeleteMine(
	not_null<QObject*> owner,
	DeleteMineRequest filter,
	bool collectExamples,
	Fn<void(const DeleteMineScan &, bool)> update,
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
	not_null<PeerData*> peer,
	int topicRoot = 0);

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
